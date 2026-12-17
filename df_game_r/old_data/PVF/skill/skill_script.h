#ifndef OLDSRV_OLD_DATA_PVF_SKILL_SKILL_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_SKILL_SKILL_SCRIPT_H_

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <utility>
#include <vector>

#include "old_game/progression/quest/quest_skill_value_types.h"
#include "old_data/PVF/equipment/datamanager/equipment_script.h"

// IDA unit: 08_quest_skill_growth/SkillLevelFeature.
struct SkillLevelFeature {
    SkillLevelFeature();
    SkillLevelFeature(const SkillLevelFeature& other);
    ~SkillLevelFeature();

    SkillLevelFeature* clear();
    SkillLevelFeature& operator=(const SkillLevelFeature& other);

    int min_level;
    int max_level;
    std::string property_name;
    std::vector<std::pair<int, int> > property_ranges;
    std::vector<float> property_values;
};

// IDA unit: 99_misc_global/STPassiveFeatureData.
struct STPassiveFeatureData {
    STPassiveFeatureData();
    ~STPassiveFeatureData();

    STPassiveFeatureData* clear();

    bool applies_to_all;
    int skill_index;
    int operation;
    int value;
};

// 0828-only [fixed level skill] metadata is kept in an external registry so
// the recovered STSkillScript/CSkill i386 layouts remain byte-exact.
struct FixedLevelSkillPolicy {
    int interval_level;
    int add_level_per_interval;
    bool apply_contract_skillmaster;
};

bool GetFixedLevelSkillPolicy(int character_job,
                              int skill_index,
                              FixedLevelSkillPolicy* policy);

// DNF12 [add level info]/[add static data] use the same five-field record.
// The client recognizes only additive absolute and additive-percent forms.
enum SkillAdditionalDataOperationType {
    SKILL_ADDITIONAL_DATA_ADD = 0,
    SKILL_ADDITIONAL_DATA_ADD_PERCENT = 1
};

struct SkillAdditionalDataOperation {
    SkillAdditionalDataOperation();

    int target_data_index;
    SkillAdditionalDataOperationType operation;
    int operation_argument;
    bool apply_to_all;
    int source_data_index;
};

// IDA CSkillList::init @0x8350C26 reads the 0828 second-grow block as six
// 0x10-byte rows: fitness at row +0/+4 and maximum level at row +8/+12.
// Keeping the row typed prevents the two pairs from being flattened into the
// wrong all-fitness-then-all-maximum order.
struct STSecondGrowTypeMatrixRow {
    int fitness[2];
    int maximum_level[2];
};

// IDA unit: 08_quest_skill_growth/STSkillScript.
// The concrete field sequence below is proven by ctor/dtor at
// 0x8375642/0x837A0FA and ImportSkillScript's typed RDAR writes.
class STSkillScript {
public:
    STSkillScript();
    ~STSkillScript();

    STSkillScript* Clear();

    int skill_index;
    std::string name;
    std::string name2;
    std::string explain;
    std::string basic_explain;
    int maximum_level;
    std::vector<int> purchase_cost;
    std::vector<int> special_purchase_cost;
    int required_level;
    int required_level_range;
    int required_rank;
    int required_guild_level;
    int required_guild_level_range;
    std::vector<int> pre_required_skill_indices;
    std::vector<int> pre_required_skill_levels;
    int type;
    int skill_class;
    int growtype_fitness[6];
    int growtype_maximum_level[6];
    STSecondGrowTypeMatrixRow second_growtype[6];
    std::vector<int> skill_fitness_second_growtype;
    float consume_mp[2];
    float maintain_mp[2];
    int casting_time[2];
    int durability_decrease_rate;
    std::vector<SkillUseItem> consume_items;
    std::vector<int> limit_count;
    int auto_limit_count_reduce;
    int cool_time[2];
    std::vector<int> skill_under_cooltime_effect;
    std::vector<int> skill_under_cooltime_effect_each;
    int auto_cooltime_apply;
    int weapon_effect_type;
    std::string icon_name;
    std::string icon_sprite;
    int icon_x;
    int icon_y;
    STKeyCommand command;
    std::string command_key_explain;
    std::vector<int> static_data;
    int static_data_type;
    std::vector<std::vector<float> > cooltime_level_info;
    // The old parser writes [level property] at +0x1b4 and [basic property]
    // at +0x1c0.  Their distinct vectors must stay in this physical order.
    std::vector<SkillLevelFeature> level_properties;
    std::vector<SkillLevelFeature> basic_properties;
    int value_1cc;
    int value_1d0;
    bool value_1d4;
    bool value_1d5;
    int physical_magical_change;
    std::vector<int> skill_fitness_growtype;
    bool steel_learning_enabled;
    int steel_learning_skill;
    int steel_learning_value;
    int steel_learning_value_2;
    std::vector<std::string> preloading_images;
    std::vector<int> purchase_gsp;
    std::vector<int> purchase_gold;
    int start_cool_time;
    int start_cool_time_value;
    int module_type;
    bool module_tag_enabled[17];
    int league_ban;
    int skill_command_advantage;
    int skill_command_advantage_value;
    int is_linked_blast;
    int linked_blast_add_point;
    int linked_blast_dec_point;
    int value_254;
    int feature_skill_index;
    int child_skill_index;
    bool feature_skill_type;
    int online;
    std::vector<STPassiveFeatureData> special_level_up;
    std::string explain_ex;
    std::string basic_explain_ex;
    std::string nut_skill_script;
    bool command_customizing;
    std::vector<int> executable_states;
    bool combo_set_enabled;
    std::vector<int> combo_set;
    std::vector<int> value_2a0;
    std::vector<int> usable_passiveobject_ids;
    bool ignore_active_status;
    std::vector<int> ignored_active_status_states;
    float tag_character_consume_mp[2];
    int tag_character_cool_time[2];
    std::vector<SkillAdditionalDataOperation> add_level_info;
    std::vector<SkillAdditionalDataOperation> add_static_data;
    bool hardcore_possible;
};

// IDA_EA: 0x8A9792F
// IDA_NAME: _Z17ImportSkillScriptP13STSkillScriptPKc17ENUM_CHARACTERJOBii
// DEMANGLED: ImportSkillScript(STSkillScript *,char const*,ENUM_CHARACTERJOB,int,int)
int ImportSkillScript(STSkillScript* script,
                      const char* filename,
                      ENUM_CHARACTERJOB character_job,
                      int module_type,
                      int script_index);

static_assert(sizeof(SkillLevelFeature) == 0x24u,
              "SkillLevelFeature IDA ABI size must stay 0x24");
static_assert(sizeof(STPassiveFeatureData) == 0x10u,
              "STPassiveFeatureData IDA ABI size must stay 0x10");
static_assert(sizeof(SkillAdditionalDataOperationType) == 0x04u,
              "DNF12 additional-data operation enum must stay 32-bit");
static_assert(offsetof(SkillAdditionalDataOperation, target_data_index) == 0x00u,
              "DNF12 additional-data target index must stay at +0x00");
static_assert(offsetof(SkillAdditionalDataOperation, operation) == 0x04u,
              "DNF12 additional-data operation must stay at +0x04");
static_assert(offsetof(SkillAdditionalDataOperation, operation_argument) == 0x08u,
              "DNF12 additional-data argument must stay at +0x08");
static_assert(offsetof(SkillAdditionalDataOperation, apply_to_all) == 0x0cu,
              "DNF12 additional-data all-target flag must stay at +0x0c");
static_assert(offsetof(SkillAdditionalDataOperation, source_data_index) == 0x10u,
              "DNF12 additional-data source index must stay at +0x10");
static_assert(sizeof(SkillAdditionalDataOperation) == 0x14u,
              "DNF12 additional-data record must stay 0x14");
static_assert(sizeof(STSecondGrowTypeMatrixRow) == 0x10u,
              "0828 second-grow matrix row must stay 0x10");
static_assert(offsetof(STSecondGrowTypeMatrixRow, fitness) == 0x00u,
              "0828 second-grow fitness pair must stay at row +0");
static_assert(offsetof(STSecondGrowTypeMatrixRow, maximum_level) == 0x08u,
              "0828 second-grow maximum pair must stay at row +8");
#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(offsetof(STSkillScript, growtype_fitness) == 0x64u,
              "0828 first-grow fitness must stay at +0x64");
static_assert(offsetof(STSkillScript, growtype_maximum_level) == 0x7cu,
              "0828 first-grow maximum must stay at +0x7c");
static_assert(offsetof(STSkillScript, second_growtype) == 0x94u,
              "0828 second-grow row matrix must stay at +0x94");
static_assert(offsetof(STSkillScript, skill_fitness_second_growtype) == 0xf4u,
              "0828 global second-grow fitness vector must stay at +0xf4");
static_assert(offsetof(STSkillScript, value_2a0) == 0x2a0u,
              "0828 STSkillScript prefix must end at +0x2a0");
static_assert(offsetof(STSkillScript, usable_passiveobject_ids) == 0x2acu,
              "DNF12 usable passiveobject vector must stay at +0x2ac");
static_assert(offsetof(STSkillScript, ignore_active_status) == 0x2b8u,
              "DNF12 ignore-active-status flag must stay at +0x2b8");
static_assert(offsetof(STSkillScript, ignored_active_status_states) == 0x2bcu,
              "DNF12 ignored-state vector must stay at +0x2bc");
static_assert(offsetof(STSkillScript, tag_character_consume_mp) == 0x2c8u,
              "DNF12 tag-character MP pair must stay at +0x2c8");
static_assert(offsetof(STSkillScript, tag_character_cool_time) == 0x2d0u,
              "DNF12 tag-character cool-time pair must stay at +0x2d0");
static_assert(offsetof(STSkillScript, add_level_info) == 0x2d8u,
              "DNF12 add-level-info vector must stay at +0x2d8");
static_assert(offsetof(STSkillScript, add_static_data) == 0x2e4u,
              "DNF12 add-static-data vector must stay at +0x2e4");
static_assert(offsetof(STSkillScript, hardcore_possible) == 0x2f0u,
              "DNF12 hardcore flag must stay at +0x2f0");
static_assert(sizeof(STSkillScript) == 0x2f4u,
              "DNF12 STSkillScript IDA ABI size must stay 0x2f4");
#endif

#endif  // OLDSRV_OLD_DATA_PVF_SKILL_SKILL_SCRIPT_H_
