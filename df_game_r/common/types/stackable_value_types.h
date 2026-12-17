#ifndef OLDSRV_GLOBAL_STACKABLE_VALUE_TYPES_H_
#define OLDSRV_GLOBAL_STACKABLE_VALUE_TYPES_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <set>
#include <string>
#include <vector>

// CLIENT_EA: ImportStackableScript_ParseDailyPurchaseLimit @ 0x02051593.
// The client stores a tri-state policy: an omitted tag is 2, the literal
// `account` is 1, and every other successfully read scope string is 0.
enum StackableDailyPurchaseScope {
    STACKABLE_DAILY_PURCHASE_SCOPE_CHARACTER_OR_OTHER = 0,
    STACKABLE_DAILY_PURCHASE_SCOPE_ACCOUNT = 1,
    STACKABLE_DAILY_PURCHASE_SCOPE_UNCONFIGURED = 2,
};

// Server-side extension numbering remains independent from the target
// client's item-type enum.  The restored server owns 0..38; append the CHN
// auto-use type without renumbering any 0828 consumer.
enum StackableServerItemTypeExtension {
    STACKABLE_SERVER_ITEM_TYPE_AUTO_USE_SPECIAL_BUFF = 39,
    STACKABLE_SERVER_ITEM_TYPE_AVATAR_GIFT = 40,
    STACKABLE_SERVER_ITEM_TYPE_EQUIPMENT_EFFECT = 41,
    STACKABLE_SERVER_ITEM_TYPE_COUPON = 42,
    STACKABLE_SERVER_ITEM_TYPE_RANDOM_REWARD_ITEM = 43,
    // Target-client enum 52.  Server numbering is an independent extension
    // after the official 0828 server's 0..38 range and must not be renumbered
    // to the client value.
    STACKABLE_SERVER_ITEM_TYPE_GOLD_KALEIDO = 44,
    // Target-client enum 46; quiz proof packets use their own command ids.
    STACKABLE_SERVER_ITEM_TYPE_QUIZ = 45,
    // Target-client enum 47; kept independent from the appended server ABI.
    STACKABLE_SERVER_ITEM_TYPE_RANDOM_DISGUISE = 46,
    // Target-client enum 48; server 38 is already usable-cera-package.
    STACKABLE_SERVER_ITEM_TYPE_COUPLE_ROOM = 47,
    // Target-client enum 50; CMD606 carries only the selected scale percent.
    STACKABLE_SERVER_ITEM_TYPE_SCALE_EFFECT = 48,
    // Target-client enum 55.  The two released items carry no dedicated PVF
    // payload beyond the common zero; their result is delivered by NOTI909.
    STACKABLE_SERVER_ITEM_TYPE_ROULETTE_BUFF = 49,
    // Target-client enums 56/57.  Both use the existing continuous-item
    // owner; the scalar is an additive success weight on the 100000 scale.
    STACKABLE_SERVER_ITEM_TYPE_USUAL_UPGRADE_BUFF = 50,
    STACKABLE_SERVER_ITEM_TYPE_AMPLIFY_UPGRADE_BUFF = 51,
    // Target-client enum 51.  This is a PvP helper catalog, not an item
    // lottery: every row names AI character, selection weight and APC level.
    STACKABLE_SERVER_ITEM_TYPE_APC_LEGACY = 52,
    STACKABLE_SERVER_ITEM_TYPE_INVALID = 53,
};

struct StackableApcLegacyCandidate {
    int32_t ai_character_id;
    int32_t selection_weight_100000;
    int32_t level;
};

// Server-only metadata nested in the DNF12 `[random]` block.  Neither the
// target client nor the official 0828 server exposes business semantics for
// columns 0/3/4, so retain the complete seven-int row without inventing a
// reward path.  The ordinary `[random list]` remains the authoritative box
// probability table.
struct StackableMonthlyItemMetadata {
    int32_t field_0;
    int32_t item_id;
    int32_t count;
    int32_t field_3;
    int32_t field_4;
    int32_t start_epoch;
    int32_t end_epoch;
};

static_assert(sizeof(StackableMonthlyItemMetadata) == 0x1Cu,
              "monthly item metadata row must stay seven int32 values");

// `[package data include usable period]` is a strictly closed table of
// three-int rows.  Keep the usable period beside the ordinary package item
// pair without merging it into `[package data]`, whose client layout differs.
struct StackablePackageDataWithUsablePeriod {
    int32_t item_index;
    int32_t item_count;
    int32_t usable_period;
};

// `[equipment separate reinforcement ticket]` is one fixed
// int/int/string/int record.  The target scripts currently use operation
// names such as `additional`; preserve all four source values until a runtime
// consumer has been proven instead of assigning an unverified interpretation.
struct StackableEquipmentSeparateReinforcementTicket {
    StackableEquipmentSeparateReinforcementTicket();
    StackableEquipmentSeparateReinforcementTicket* clear();

    int32_t primary_value;
    int32_t secondary_value;
    std::string operation;
    int32_t reinforcement_value;
};

struct StackableLotteryRequiredItem {
    int32_t item_index;
    int32_t item_count;
};

// `[auto rooting]` is one closed string/int/int record.  The registered
// target has only `myself, 1800000, 0`; no official-server consumer proves
// the meaning of the two numeric columns, so keep them explicitly raw.
struct StackableAutoRootingMetadata {
    StackableAutoRootingMetadata();
    StackableAutoRootingMetadata* clear();

    std::string target;
    int32_t raw_value_1;
    int32_t raw_value_2;
};

// `[bp recovery]` is a fixed operation/amount/duration/target record.
struct StackableBpRecoveryMetadata {
    StackableBpRecoveryMetadata();
    StackableBpRecoveryMetadata* clear();

    std::string operation;
    int32_t amount;
    int32_t duration;
    std::string target;
};

struct StackableBuffAdditionalValueMetadata {
    StackableBuffAdditionalValueMetadata();
    StackableBuffAdditionalValueMetadata* clear();

    std::string operation;
    int32_t value;
};

// Rows from the strictly closed `[convert boost item]` table.
struct StackableConvertBoostItemMetadata {
    StackableConvertBoostItemMetadata();

    int32_t item_index;
    std::string start_time;
    std::string end_time;
};

// The target exposes three strictly typed five-column rows per registered
// `[shared effect ani]` block.  Only the animation path and final mode are
// self-describing; retain the other columns verbatim until a consumer is
// proven.
struct StackableSharedEffectAnimationMetadata {
    StackableSharedEffectAnimationMetadata();

    int32_t raw_value_0;
    std::string animation_path;
    std::string raw_string_2;
    int32_t raw_value_3;
    std::string mode;
};

// `[chn random image percent]` is an ordered table.  Every row starts with
// three 32-bit values and carries either two or three animation strings in
// the registered corpus.  The numeric meanings and animation roles are not
// assigned until a runtime consumer is proven.
struct StackableRandomImagePercentMetadata {
    StackableRandomImagePercentMetadata();

    int32_t raw_value_0;
    int32_t raw_value_1;
    int32_t raw_value_2;
    std::vector<std::string> animation_paths;
};

// One exact string/string/int row from `[disguise appendage]`.
struct StackableDisguiseAppendageMetadata {
    StackableDisguiseAppendageMetadata();

    std::string property;
    std::string operation;
    int32_t value;
};

// The literal `[group]` marker is structural and is therefore not stored in
// each `[emancipate grow apply]` row; the six source integers remain raw.
struct StackableEmancipateGrowApplyMetadata {
    StackableEmancipateGrowApplyMetadata();

    int32_t values[6];
};

// Two exact int32 bit patterns from `[emancipate material revision]`.
// In particular, target 4294967295 and legacy -1 both become 0xFFFFFFFF.
struct StackableEmancipateMaterialRevisionMetadata {
    StackableEmancipateMaterialRevisionMetadata();

    int32_t raw_value_0;
    int32_t raw_value_1;
};

enum StackableCustomUpgradeType {
    STACKABLE_CUSTOM_UPGRADE_NORMAL = 0,
    STACKABLE_CUSTOM_UPGRADE_PC_ROOM_RENTAL = 1,
    STACKABLE_CUSTOM_UPGRADE_AMPLIFY = 2,
    STACKABLE_CUSTOM_UPGRADE_COST_FREE_EVENT = 3,
    STACKABLE_CUSTOM_UPGRADE_CHARM_TABLE = 4,
    STACKABLE_CUSTOM_UPGRADE_DIMENSION_CHARM_TABLE = 5,
    STACKABLE_CUSTOM_UPGRADE_HIGH_RANKING = 6,
    STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_20 = 7,
    STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_30 = 8,
    STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_40 = 9,
    STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_50 = 10,
    STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_60 = 11,
    STACKABLE_CUSTOM_UPGRADE_UNKNOWN = 12,
};

// CLIENT_EA: CustomUpgradeType_FromName @0x01FA3430.
// Equipment and stackable importers share this exact official vocabulary.
int CustomUpgradeTypeFromName(const std::string& value);

// Server-owned projection of the six PVF columns in the literal client tag
// `[element attack posion]`.  Do not copy the client vtable/refcount prefix:
// the formal server row retains only evidence-backed values.
struct StackableElementAttackPoisonMetadata {
    StackableElementAttackPoisonMetadata();

    int32_t element_type;
    int32_t effect_magnitude;
    int32_t duration_milliseconds;
    int32_t targets_myself;
    int32_t candidate_threshold;
    int32_t special_mode;
};

// The client checks only length 19 and delegates calendar normalization to
// its local _mktime32 CRT.  Keep both the source text and the portable server
// projection; this metadata is not itself an authorization/time gate.
struct StackableUsableDateTimeMetadata {
    StackableUsableDateTimeMetadata();
    StackableUsableDateTimeMetadata* clear();

    std::string raw_value;
    int32_t local_time32;
    int32_t configured;
};

// Lossless server-side representation of the three registered random-box
// families.  Each integer block retains its own source boundary; it must not
// be folded into STItemScript::int_data, which is a single replace-on-read
// buffer.  No reward meaning is assigned to the raw columns here.
struct StackableRandomBoxMetadata {
    StackableRandomBoxMetadata();
    StackableRandomBoxMetadata* clear();

    std::vector<std::vector<int32_t> > integer_blocks;
    std::vector<int32_t> sealing_removal_values;
    std::string not_enough_item_message;
    int32_t configured;
};

// Target-client fixed record behind `[enchant random]`.  Parsing updates this
// object in place so field-level failures retain the already written prefix.
struct StackableEnchantRandomMetadata {
    StackableEnchantRandomMetadata();
    StackableEnchantRandomMetadata* clear();

    int32_t grades[7];
    int32_t grade_count;
    int32_t slot;
    int32_t seal;
    int32_t enchant_row_count;
    int32_t first_enchant_grade;
    int32_t weights[20];
};

struct StackableEquipmentLevelProbability {
    StackableEquipmentLevelProbability();

    uint8_t equipment_level;
    uint8_t reserved_01[3];
    int32_t probability;
};

enum StackableEquipmentConditionKind {
    STACKABLE_EQUIPMENT_CONDITION_RARITY = 0,
    STACKABLE_EQUIPMENT_CONDITION_MINIMUM_LEVEL = 1,
    STACKABLE_EQUIPMENT_CONDITION_MAXIMUM_LEVEL = 2,
};

struct StackableEquipmentLevelEmancipateMetadata {
    StackableEquipmentLevelEmancipateMetadata();
    StackableEquipmentLevelEmancipateMetadata* clear();

    uint8_t equipment_upgrade_level;
    uint8_t reserved_01[3];
    std::vector<StackableEquipmentLevelProbability> probability_rows;
    std::map<int32_t, uint8_t> condition_by_kind;
    std::set<int32_t> ignored_indices;
};

// The two random-APC tables use a six-int row that is intentionally distinct
// from the legacy five-int STSummonApc singleton.  Only the first column is
// proved to be an AI-character id; the remaining values stay neutral until a
// runtime consumer establishes their meanings.
struct StackableRandomApcMetadata {
    StackableRandomApcMetadata();

    int32_t ai_character_id;
    int32_t raw_parameter_1;
    int32_t raw_parameter_2;
    int32_t raw_parameter_3;
    int32_t raw_parameter_4;
    int32_t raw_parameter_5;
    uint8_t enabled;
    uint8_t reserved_19[3];
};

// The client stores the display text and parsed time32.  The server also
// retains the source timestamp so malformed-content investigations do not
// have to reconstruct it from local-time calendar rules.
struct StackableScheduledFlavorTextMetadata {
    StackableScheduledFlavorTextMetadata();

    std::string source_datetime;
    std::string flavor_text;
    int32_t local_time32;
};

// DNF12 Stackable fields that are registered and structurally closed but do
// not yet have a proven official-server business consumer.  This is formal
// item prototype state: STStackableScript parses it atomically and
// CStackableItem receives the complete value through set_item().
struct StackableScriptMetadata {
    StackableScriptMetadata();
    StackableScriptMetadata* clear();

    int32_t use_broadcast;
    std::vector<StackablePackageDataWithUsablePeriod>
        package_data_with_usable_period;
    std::string color_tag_explain;
    std::vector<int> action_usable_dungeon_ids;
    std::string create_date;
    std::vector<int> reinforcement_usable_item_ids;
    StackableEquipmentSeparateReinforcementTicket
        equipment_separate_reinforcement_ticket;
    int32_t equipment_separate_reinforcement_ticket_configured;
    int32_t reward_equipment_count;
    StackableLotteryRequiredItem lottery_required_item;
    int32_t lottery_required_item_configured;
    std::vector<int> stackable_action_limit_indexes;
    int32_t restrict_buy_level_cashshop;
    std::vector<int> appendage_stackable_buff_indexes;
    int32_t hide_booster_info;
    int32_t auto_use_on_drop;
    int32_t daily_rebirth_box;
    int32_t flavor;
    int32_t payback_charac_disable;
    int32_t using_limit_info;

    std::string apid_string;
    std::vector<int> action_disable_map_ids;
    int32_t add_price;
    int32_t add_price_configured;
    StackableAutoRootingMetadata auto_rooting;
    int32_t avatar_gift_type;
    StackableBpRecoveryMetadata bp_recovery;
    StackableBuffAdditionalValueMetadata buff_additional_value;
    std::vector<StackableConvertBoostItemMetadata> convert_boost_items;
    int32_t correct_answer_item_index;
    int32_t incorrect_answer_item_index;
    int32_t guild_member_point;
    int32_t invisible_stack_limit;
    int32_t is_protection_of_god;
    int32_t must_use_at_pcbang;
    int32_t open_broadcasting_info;
    std::string open_confirm_window_on_use;
    int32_t purchase_limit_belmaias_grade;
    int32_t recipe_output_upgradable;
    int32_t recipe_output_upgradable_configured;
    std::vector<StackableSharedEffectAnimationMetadata>
        shared_effect_animations;
    std::vector<int> unusable_check_from_own_item_ids;
    std::vector<StackableRandomImagePercentMetadata>
        random_image_percent_rows;
    std::vector<StackableDisguiseAppendageMetadata> disguise_appendages;
    std::vector<StackableEmancipateGrowApplyMetadata>
        emancipate_grow_apply_groups;
    std::vector<StackableEmancipateMaterialRevisionMetadata>
        emancipate_material_revisions;
    std::vector<std::string> stackable_appendage_paths;
    StackableRandomBoxMetadata random_box;
    StackableRandomBoxMetadata goblin_random_box;
    StackableRandomBoxMetadata samsung_random_box;
    std::string random_not_enough_item_message;
    std::vector<int32_t> booster_category_autoget_item_ids;
    int32_t custom_upgrade_type;
    std::vector<StackableElementAttackPoisonMetadata>
        element_attack_poison_rows;
    std::map<int32_t, uint8_t> emancipate_maximum_by_kind;
    StackableUsableDateTimeMetadata usable_datetime;
    StackableEnchantRandomMetadata enchant_random;
    StackableEquipmentLevelEmancipateMetadata equipment_level_emancipate;
    std::vector<StackableRandomApcMetadata> male_random_apc_rows;
    std::vector<StackableRandomApcMetadata> female_random_apc_rows;
    std::vector<StackableScheduledFlavorTextMetadata>
        scheduled_flavor_text_rows;
    std::set<int32_t> stackable_action_limit_index_set;
    std::map<int32_t, int32_t> stackable_action_pair_index_map;
    std::map<int32_t, std::vector<int32_t> >
        stackable_action_result_limit_indexes_by_group;
    std::map<int32_t, int32_t>
        stackable_action_result_limit_value_totals_by_group;
    std::set<int32_t> usable_dungeon_ids;
    int32_t usable_dungeon_tooltip_enabled;
    std::vector<int32_t> usable_equipment_types;
    int32_t usable_equipment_types_configured;
};

static_assert(sizeof(StackablePackageDataWithUsablePeriod) == 0x0Cu,
              "package usable-period row must stay three int32 values");
static_assert(sizeof(StackableLotteryRequiredItem) == 0x08u,
              "lottery required-item row must stay two int32 values");
static_assert(sizeof(StackableApcLegacyCandidate) == 0x0Cu,
              "APC legacy candidate must stay three int32 values");
static_assert(sizeof(StackableAutoRootingMetadata) == 0x0Cu,
              "auto-rooting record layout drifted");
static_assert(sizeof(StackableBpRecoveryMetadata) == 0x10u,
              "BP-recovery record layout drifted");
static_assert(sizeof(StackableBuffAdditionalValueMetadata) == 0x08u,
              "buff-additional-value record layout drifted");
static_assert(sizeof(StackableConvertBoostItemMetadata) == 0x0Cu,
              "convert-boost-item row layout drifted");
static_assert(sizeof(StackableSharedEffectAnimationMetadata) == 0x14u,
              "shared-effect-animation row layout drifted");
static_assert(sizeof(StackableRandomImagePercentMetadata) == 0x18u,
              "random-image-percent row layout drifted");
static_assert(sizeof(StackableDisguiseAppendageMetadata) == 0x0Cu,
              "disguise-appendage row layout drifted");
static_assert(sizeof(StackableEmancipateGrowApplyMetadata) == 0x18u,
              "emancipate-grow row layout drifted");
static_assert(sizeof(StackableEmancipateMaterialRevisionMetadata) == 0x08u,
              "emancipate-material row layout drifted");
static_assert(sizeof(StackableElementAttackPoisonMetadata) == 0x18u,
              "element-attack-poison row must retain six int32 columns");
static_assert(sizeof(StackableUsableDateTimeMetadata) == 0x0Cu,
              "usable-datetime metadata layout drifted");
static_assert(sizeof(StackableRandomBoxMetadata) == 0x20u,
              "random-box metadata layout drifted");
static_assert(sizeof(StackableEnchantRandomMetadata) == 0x80u,
              "enchant-random metadata layout drifted");
static_assert(offsetof(StackableEquipmentLevelProbability, probability) ==
                  0x04u &&
                  sizeof(StackableEquipmentLevelProbability) == 0x08u,
              "equipment-level probability row layout drifted");
static_assert(
    offsetof(StackableEquipmentLevelEmancipateMetadata, probability_rows) ==
            0x04u &&
        offsetof(StackableEquipmentLevelEmancipateMetadata,
                 condition_by_kind) == 0x10u &&
        offsetof(StackableEquipmentLevelEmancipateMetadata,
                 ignored_indices) == 0x28u &&
        sizeof(StackableEquipmentLevelEmancipateMetadata) == 0x40u,
    "equipment-level emancipate metadata layout drifted");
static_assert(sizeof(StackableRandomApcMetadata) == 0x1Cu &&
                  offsetof(StackableRandomApcMetadata, enabled) == 0x18u,
              "random-APC row must retain six int32 values plus enabled");
static_assert(sizeof(StackableScheduledFlavorTextMetadata) == 0x0Cu &&
                  offsetof(StackableScheduledFlavorTextMetadata,
                           local_time32) == 0x08u,
              "scheduled-flavor row ABI drifted");
static_assert(
    offsetof(StackableEquipmentSeparateReinforcementTicket, operation) ==
            0x08u &&
        sizeof(StackableEquipmentSeparateReinforcementTicket) == 0x10u,
    "equipment separate reinforcement ticket row layout drifted");
static_assert(
        offsetof(StackableScriptMetadata, package_data_with_usable_period) ==
            0x04u &&
        offsetof(StackableScriptMetadata, equipment_separate_reinforcement_ticket) ==
            0x30u &&
        offsetof(StackableScriptMetadata, stackable_action_limit_indexes) ==
            0x54u &&
        offsetof(StackableScriptMetadata, hide_booster_info) == 0x70u &&
        offsetof(StackableScriptMetadata, apid_string) == 0x88u &&
        offsetof(StackableScriptMetadata, action_disable_map_ids) == 0x8Cu &&
        offsetof(StackableScriptMetadata, auto_rooting) == 0xA0u &&
        offsetof(StackableScriptMetadata, bp_recovery) == 0xB0u &&
        offsetof(StackableScriptMetadata, convert_boost_items) == 0xC8u &&
        offsetof(StackableScriptMetadata, shared_effect_animations) == 0x100u &&
        offsetof(StackableScriptMetadata, unusable_check_from_own_item_ids) ==
            0x10Cu &&
        offsetof(StackableScriptMetadata, random_image_percent_rows) ==
            0x118u &&
        offsetof(StackableScriptMetadata, disguise_appendages) == 0x124u &&
        offsetof(StackableScriptMetadata, emancipate_grow_apply_groups) ==
            0x130u &&
        offsetof(StackableScriptMetadata, emancipate_material_revisions) ==
            0x13Cu &&
        offsetof(StackableScriptMetadata, stackable_appendage_paths) ==
            0x148u &&
        offsetof(StackableScriptMetadata, random_box) == 0x154u &&
        offsetof(StackableScriptMetadata, goblin_random_box) == 0x174u &&
        offsetof(StackableScriptMetadata, samsung_random_box) == 0x194u &&
        offsetof(StackableScriptMetadata, random_not_enough_item_message) ==
            0x1B4u &&
        offsetof(StackableScriptMetadata,
                 booster_category_autoget_item_ids) == 0x1B8u &&
        offsetof(StackableScriptMetadata, custom_upgrade_type) == 0x1C4u &&
        offsetof(StackableScriptMetadata, element_attack_poison_rows) ==
            0x1C8u &&
        offsetof(StackableScriptMetadata, emancipate_maximum_by_kind) ==
            0x1D4u &&
        offsetof(StackableScriptMetadata, usable_datetime) == 0x1ECu &&
        offsetof(StackableScriptMetadata, enchant_random) == 0x1F8u &&
        offsetof(StackableScriptMetadata, equipment_level_emancipate) ==
            0x278u &&
        offsetof(StackableScriptMetadata, male_random_apc_rows) == 0x2B8u &&
        offsetof(StackableScriptMetadata, female_random_apc_rows) == 0x2C4u &&
        offsetof(StackableScriptMetadata, scheduled_flavor_text_rows) ==
            0x2D0u &&
        offsetof(StackableScriptMetadata,
                 stackable_action_limit_index_set) == 0x2DCu &&
        offsetof(StackableScriptMetadata,
                 stackable_action_pair_index_map) == 0x2F4u &&
        offsetof(StackableScriptMetadata,
                 stackable_action_result_limit_indexes_by_group) == 0x30Cu &&
        offsetof(StackableScriptMetadata,
                 stackable_action_result_limit_value_totals_by_group) ==
            0x324u &&
        offsetof(StackableScriptMetadata, usable_dungeon_ids) == 0x33Cu &&
        offsetof(StackableScriptMetadata,
                 usable_dungeon_tooltip_enabled) == 0x354u &&
        offsetof(StackableScriptMetadata, usable_equipment_types) == 0x358u &&
        offsetof(StackableScriptMetadata,
                 usable_equipment_types_configured) == 0x364u &&
        sizeof(StackableScriptMetadata) == 0x368u,
    "StackableScriptMetadata legacy-string ABI layout drifted");


// IDA unit: 99_misc_global/STRecovery. Public value record embedded by
// IDA_EA: STRecovery @0x89C3098/0x89C30AC; STBuff @0x89C3194/0x89C31A8;
// StackableItemData @0x891BCCC/0x891BCE0.
// STStackableScript; full stackable import/population remains B-owned.
struct STRecovery {
    STRecovery();

    STRecovery* clear();

    uint8_t sign;
    uint8_t reserved_01[3];
    int32_t value;
    int32_t duration;
    int32_t target;
    uint8_t enabled;
    uint8_t reserved_11[3];
};

static_assert(sizeof(STRecovery) == 0x14u,
              "STRecovery IDA ABI size must stay 0x14");

// IDA unit: 99_misc_global/STStatusRecovery.
struct STStatusRecovery {
    STStatusRecovery();

    STStatusRecovery* clear();

    int32_t status_type;
    int32_t value;
    int32_t target;
    int32_t value_0c;
    uint8_t enabled;
    uint8_t reserved_11[3];
};

static_assert(sizeof(STStatusRecovery) == 0x14u,
              "STStatusRecovery IDA ABI size must stay 0x14");

// IDA unit: 99_misc_global/STBuff.
struct STBuff {
    STBuff();

    STBuff* clear();

    int32_t buff_type;
    int32_t value;
    int32_t target;
    uint8_t enabled;
    uint8_t reserved_0d[3];
};

static_assert(sizeof(STBuff) == 0x10u,
              "STBuff IDA ABI size must stay 0x10");

// IDA unit: 99_misc_global/STSummonMonster.
struct STSummonMonster {
    STSummonMonster();

    STSummonMonster* clear();

    int32_t values_00[6];
    uint8_t enabled;
    uint8_t reserved_19[3];
};

static_assert(sizeof(STSummonMonster) == 0x1Cu,
              "STSummonMonster IDA ABI size must stay 0x1C");

// IDA unit: 99_misc_global/STSummonApc.
struct STSummonApc {
    STSummonApc();

    STSummonApc* clear();

    int32_t values_00[5];
    uint8_t enabled;
    uint8_t reserved_15[3];
};

static_assert(sizeof(STSummonApc) == 0x18u,
              "STSummonApc IDA ABI size must stay 0x18");

// IDA unit: 99_misc_global/STPassiveObjectInStackable.
struct STPassiveObjectInStackable {
    STPassiveObjectInStackable();
    ~STPassiveObjectInStackable();

    int32_t values_00[5];
};

static_assert(sizeof(STPassiveObjectInStackable) == 0x14u,
              "STPassiveObjectInStackable IDA ABI size must stay 0x14");

// IDA unit: 99_misc_global/STStackablePackageData.
struct STStackablePackageData {
    STStackablePackageData();
    ~STStackablePackageData();

    int32_t item_index;
    int32_t item_count;
};

static_assert(sizeof(STStackablePackageData) == 0x08u,
              "STStackablePackageData IDA ABI size must stay 0x08");

// IDA unit: 99_misc_global/StackableItemData. Public reward item payload used
// by stackable reward containers; importer/container behavior remains owner
// work in DataManager/event modules.
struct StackableItemData {
    StackableItemData();
    ~StackableItemData();

    StackableItemData* clear();

    int32_t item_index;  // +0x00, default -1
    int32_t item_count;  // +0x04
};

static_assert(sizeof(StackableItemData) == 0x08u,
              "StackableItemData IDA ABI size must stay 0x08");

static_assert(offsetof(STRecovery, value) == 0x04u &&
                  offsetof(STRecovery, enabled) == 0x10u,
              "STRecovery IDA field offsets must stay exact");
static_assert(offsetof(STStatusRecovery, enabled) == 0x10u,
              "STStatusRecovery IDA enabled offset must stay 0x10");
static_assert(offsetof(STBuff, enabled) == 0x0cu,
              "STBuff IDA enabled offset must stay 0x0C");
static_assert(offsetof(STSummonMonster, enabled) == 0x18u,
              "STSummonMonster IDA enabled offset must stay 0x18");
static_assert(offsetof(STSummonApc, enabled) == 0x14u,
              "STSummonApc IDA enabled offset must stay 0x14");
static_assert(offsetof(STStackablePackageData, item_count) == 0x04u,
              "STStackablePackageData IDA item-count offset must stay 0x04");


#endif  // OLDSRV_GLOBAL_STACKABLE_VALUE_TYPES_H_
