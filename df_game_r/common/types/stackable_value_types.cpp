#include "common/types/stackable_value_types.h"


int CustomUpgradeTypeFromName(const std::string& value) {
    if (value == "normal") return STACKABLE_CUSTOM_UPGRADE_NORMAL;
    if (value == "pc_room_rental") {
        return STACKABLE_CUSTOM_UPGRADE_PC_ROOM_RENTAL;
    }
    if (value == "amplify") return STACKABLE_CUSTOM_UPGRADE_AMPLIFY;
    if (value == "item_upgrade_cost_free_event") {
        return STACKABLE_CUSTOM_UPGRADE_COST_FREE_EVENT;
    }
    if (value == "charm_upgrade_table") {
        return STACKABLE_CUSTOM_UPGRADE_CHARM_TABLE;
    }
    if (value == "dimensions_space_charm_upgrade_table") {
        return STACKABLE_CUSTOM_UPGRADE_DIMENSION_CHARM_TABLE;
    }
    if (value == "chn_high_ranking") {
        return STACKABLE_CUSTOM_UPGRADE_HIGH_RANKING;
    }
    if (value == "infinite_upgrade_event_20_level") {
        return STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_20;
    }
    if (value == "infinite_upgrade_event_30_level") {
        return STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_30;
    }
    if (value == "infinite_upgrade_event_40_level") {
        return STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_40;
    }
    if (value == "infinite_upgrade_event_50_level") {
        return STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_50;
    }
    if (value == "infinite_upgrade_event_60_level") {
        return STACKABLE_CUSTOM_UPGRADE_INFINITE_EVENT_LEVEL_60;
    }
    return STACKABLE_CUSTOM_UPGRADE_UNKNOWN;
}


StackableEquipmentSeparateReinforcementTicket::
    StackableEquipmentSeparateReinforcementTicket()
    : operation() {
    clear();
}

StackableEquipmentSeparateReinforcementTicket*
StackableEquipmentSeparateReinforcementTicket::clear() {
    primary_value = 0;
    secondary_value = 0;
    operation.clear();
    reinforcement_value = 0;
    return this;
}

StackableAutoRootingMetadata::StackableAutoRootingMetadata()
    : target() {
    clear();
}

StackableAutoRootingMetadata* StackableAutoRootingMetadata::clear() {
    target.clear();
    raw_value_1 = 0;
    raw_value_2 = 0;
    return this;
}

StackableBpRecoveryMetadata::StackableBpRecoveryMetadata()
    : operation(), target() {
    clear();
}

StackableBpRecoveryMetadata* StackableBpRecoveryMetadata::clear() {
    operation.clear();
    amount = 0;
    duration = 0;
    target.clear();
    return this;
}

StackableBuffAdditionalValueMetadata::
    StackableBuffAdditionalValueMetadata()
    : operation() {
    clear();
}

StackableBuffAdditionalValueMetadata*
StackableBuffAdditionalValueMetadata::clear() {
    operation.clear();
    value = 0;
    return this;
}

StackableConvertBoostItemMetadata::StackableConvertBoostItemMetadata()
    : item_index(0), start_time(), end_time() {
}

StackableSharedEffectAnimationMetadata::
    StackableSharedEffectAnimationMetadata()
    : raw_value_0(0),
      animation_path(),
      raw_string_2(),
      raw_value_3(0),
      mode() {
}

StackableRandomImagePercentMetadata::
    StackableRandomImagePercentMetadata()
    : raw_value_0(0),
      raw_value_1(0),
      raw_value_2(0),
      animation_paths() {
}

StackableDisguiseAppendageMetadata::
    StackableDisguiseAppendageMetadata()
    : property(), operation(), value(0) {
}

StackableEmancipateGrowApplyMetadata::
    StackableEmancipateGrowApplyMetadata() {
    for (int index = 0; index != 6; ++index) {
        values[index] = 0;
    }
}

StackableEmancipateMaterialRevisionMetadata::
    StackableEmancipateMaterialRevisionMetadata()
    : raw_value_0(0), raw_value_1(0) {
}

StackableElementAttackPoisonMetadata::
    StackableElementAttackPoisonMetadata()
    : element_type(-1),
      effect_magnitude(0),
      duration_milliseconds(0),
      targets_myself(0),
      candidate_threshold(0),
      special_mode(0) {
}

StackableUsableDateTimeMetadata::StackableUsableDateTimeMetadata()
    : raw_value() {
    clear();
}

StackableUsableDateTimeMetadata*
StackableUsableDateTimeMetadata::clear() {
    raw_value.clear();
    local_time32 = 0;
    configured = 0;
    return this;
}

StackableRandomBoxMetadata::StackableRandomBoxMetadata()
    : integer_blocks(),
      sealing_removal_values(),
      not_enough_item_message(),
      configured(0) {
}

StackableRandomBoxMetadata* StackableRandomBoxMetadata::clear() {
    integer_blocks.clear();
    sealing_removal_values.clear();
    not_enough_item_message.clear();
    configured = 0;
    return this;
}

StackableEnchantRandomMetadata::StackableEnchantRandomMetadata() {
    clear();
}

StackableEnchantRandomMetadata* StackableEnchantRandomMetadata::clear() {
    for (int index = 0; index != 7; ++index) {
        grades[index] = 0;
    }
    grade_count = 0;
    slot = 0;
    seal = 0;
    enchant_row_count = 0;
    first_enchant_grade = 0;
    for (int index = 0; index != 20; ++index) {
        weights[index] = 0;
    }
    return this;
}

StackableEquipmentLevelProbability::StackableEquipmentLevelProbability()
    : equipment_level(0), probability(0) {
    reserved_01[0] = 0;
    reserved_01[1] = 0;
    reserved_01[2] = 0;
}

StackableEquipmentLevelEmancipateMetadata::
    StackableEquipmentLevelEmancipateMetadata()
    : probability_rows(), condition_by_kind(), ignored_indices() {
    clear();
}

StackableEquipmentLevelEmancipateMetadata*
StackableEquipmentLevelEmancipateMetadata::clear() {
    equipment_upgrade_level = 0;
    reserved_01[0] = 0;
    reserved_01[1] = 0;
    reserved_01[2] = 0;
    probability_rows.clear();
    condition_by_kind.clear();
    ignored_indices.clear();
    return this;
}

StackableRandomApcMetadata::StackableRandomApcMetadata()
    : ai_character_id(0),
      raw_parameter_1(0),
      raw_parameter_2(0),
      raw_parameter_3(0),
      raw_parameter_4(0),
      raw_parameter_5(0),
      enabled(0) {
    reserved_19[0] = 0;
    reserved_19[1] = 0;
    reserved_19[2] = 0;
}

StackableScheduledFlavorTextMetadata::
    StackableScheduledFlavorTextMetadata()
    : source_datetime(), flavor_text(), local_time32(0) {
}

StackableScriptMetadata::StackableScriptMetadata()
    : package_data_with_usable_period(),
      color_tag_explain(),
      action_usable_dungeon_ids(),
      create_date(),
      reinforcement_usable_item_ids(),
      equipment_separate_reinforcement_ticket(),
      stackable_action_limit_indexes(),
      appendage_stackable_buff_indexes(),
      apid_string(),
      action_disable_map_ids(),
      auto_rooting(),
      bp_recovery(),
      buff_additional_value(),
      convert_boost_items(),
      open_confirm_window_on_use(),
      shared_effect_animations(),
      unusable_check_from_own_item_ids(),
      random_image_percent_rows(),
      disguise_appendages(),
      emancipate_grow_apply_groups(),
      emancipate_material_revisions(),
      stackable_appendage_paths(),
      random_box(),
      goblin_random_box(),
      samsung_random_box(),
      random_not_enough_item_message(),
      booster_category_autoget_item_ids(),
      element_attack_poison_rows(),
      emancipate_maximum_by_kind(),
      usable_datetime(),
      enchant_random(),
      equipment_level_emancipate(),
      male_random_apc_rows(),
      female_random_apc_rows(),
      scheduled_flavor_text_rows(),
      stackable_action_limit_index_set(),
      stackable_action_pair_index_map(),
      stackable_action_result_limit_indexes_by_group(),
      stackable_action_result_limit_value_totals_by_group(),
      usable_dungeon_ids(),
      usable_equipment_types() {
    clear();
}

StackableScriptMetadata* StackableScriptMetadata::clear() {
    use_broadcast = 0;
    package_data_with_usable_period.clear();
    color_tag_explain.clear();
    action_usable_dungeon_ids.clear();
    create_date.clear();
    reinforcement_usable_item_ids.clear();
    equipment_separate_reinforcement_ticket.clear();
    equipment_separate_reinforcement_ticket_configured = 0;
    reward_equipment_count = 0;
    lottery_required_item.item_index = 0;
    lottery_required_item.item_count = 0;
    lottery_required_item_configured = 0;
    stackable_action_limit_indexes.clear();
    restrict_buy_level_cashshop = 0;
    appendage_stackable_buff_indexes.clear();
    hide_booster_info = 0;
    auto_use_on_drop = 0;
    daily_rebirth_box = 0;
    flavor = 0;
    payback_charac_disable = 0;
    using_limit_info = 0;
    apid_string.clear();
    action_disable_map_ids.clear();
    add_price = 0;
    add_price_configured = 0;
    auto_rooting.clear();
    avatar_gift_type = 0;
    bp_recovery.clear();
    buff_additional_value.clear();
    convert_boost_items.clear();
    correct_answer_item_index = 0;
    incorrect_answer_item_index = 0;
    guild_member_point = 0;
    invisible_stack_limit = 0;
    is_protection_of_god = 0;
    must_use_at_pcbang = 0;
    open_broadcasting_info = 0;
    open_confirm_window_on_use.clear();
    purchase_limit_belmaias_grade = 0;
    recipe_output_upgradable = 0;
    recipe_output_upgradable_configured = 0;
    shared_effect_animations.clear();
    unusable_check_from_own_item_ids.clear();
    random_image_percent_rows.clear();
    disguise_appendages.clear();
    emancipate_grow_apply_groups.clear();
    emancipate_material_revisions.clear();
    stackable_appendage_paths.clear();
    random_box.clear();
    goblin_random_box.clear();
    samsung_random_box.clear();
    random_not_enough_item_message.clear();
    booster_category_autoget_item_ids.clear();
    custom_upgrade_type = STACKABLE_CUSTOM_UPGRADE_NORMAL;
    element_attack_poison_rows.clear();
    emancipate_maximum_by_kind.clear();
    usable_datetime.clear();
    enchant_random.clear();
    equipment_level_emancipate.clear();
    male_random_apc_rows.clear();
    female_random_apc_rows.clear();
    scheduled_flavor_text_rows.clear();
    stackable_action_limit_index_set.clear();
    stackable_action_pair_index_map.clear();
    stackable_action_result_limit_indexes_by_group.clear();
    stackable_action_result_limit_value_totals_by_group.clear();
    usable_dungeon_ids.clear();
    usable_dungeon_tooltip_enabled = 0;
    usable_equipment_types.clear();
    usable_equipment_types_configured = 0;
    return this;
}


// IDA_EA: 0x89C3098
// IDA_NAME: _ZN10STRecoveryC2Ev
// DEMANGLED: STRecovery::STRecovery(void)
STRecovery::STRecovery() {
    clear();
}

// IDA_EA: 0x89C30AC
// IDA_NAME: _ZN10STRecovery5clearEv
// DEMANGLED: STRecovery::clear(void)
STRecovery* STRecovery::clear() {
    sign = 0;
    value = 0;
    duration = 0;
    target = 0;
    enabled = 0;
    return this;
}

// IDA_EA: 0x89C30DC
// IDA_NAME: _ZN16STStatusRecoveryC2Ev
// DEMANGLED: STStatusRecovery::STStatusRecovery(void)
STStatusRecovery::STStatusRecovery() {
    clear();
}

// IDA_EA: 0x89C30F0
// IDA_NAME: _ZN16STStatusRecovery5clearEv
// DEMANGLED: STStatusRecovery::clear(void)
STStatusRecovery* STStatusRecovery::clear() {
    status_type = 0;
    value = 0;
    target = 0;
    value_0c = 0;
    enabled = 0;
    return this;
}

// IDA_EA: 0x89C3194
// IDA_NAME: _ZN6STBuffC2Ev
// DEMANGLED: STBuff::STBuff(void)
STBuff::STBuff() {
    clear();
}

// IDA_EA: 0x89C31A8
// IDA_NAME: _ZN6STBuff5clearEv
// DEMANGLED: STBuff::clear(void)
STBuff* STBuff::clear() {
    buff_type = 0;
    value = 0;
    target = 0;
    enabled = 0;
    return this;
}

// IDA_EA: 0x89C31D2
// IDA_NAME: _ZN15STSummonMonsterC2Ev
// DEMANGLED: STSummonMonster::STSummonMonster(void)
STSummonMonster::STSummonMonster() {
    clear();
}

// IDA_EA: 0x89C31E6
// IDA_NAME: _ZN15STSummonMonster5clearEv
// DEMANGLED: STSummonMonster::clear(void)
STSummonMonster* STSummonMonster::clear() {
    for (int index = 0; index != 6; ++index) {
        values_00[index] = 0;
    }
    enabled = 0;
    return this;
}

// IDA_EA: 0x89C3238
// IDA_NAME: _ZN11STSummonApcC2Ev
// DEMANGLED: STSummonApc::STSummonApc(void)
STSummonApc::STSummonApc() {
    clear();
}

// IDA_EA: 0x89C324C
// IDA_NAME: _ZN11STSummonApc5clearEv
// DEMANGLED: STSummonApc::clear(void)
STSummonApc* STSummonApc::clear() {
    for (int index = 0; index != 5; ++index) {
        values_00[index] = 0;
    }
    enabled = 0;
    return this;
}

// IDA_EA: 0x89C34E8
// IDA_NAME: _ZN26STPassiveObjectInStackableC2Ev
// DEMANGLED: STPassiveObjectInStackable::STPassiveObjectInStackable(void)
STPassiveObjectInStackable::STPassiveObjectInStackable() {
    for (int index = 0; index != 5; ++index) {
        values_00[index] = 0;
    }
}

// IDA_EA: 0x89D30BC
// IDA_NAME: _ZN26STPassiveObjectInStackableD2Ev
// DEMANGLED: STPassiveObjectInStackable::~STPassiveObjectInStackable()
STPassiveObjectInStackable::~STPassiveObjectInStackable() {
}

// IDA_EA: 0x8919346
// IDA_NAME: _ZN22STStackablePackageDataC2Ev
// DEMANGLED: STStackablePackageData::STStackablePackageData(void)
STStackablePackageData::STStackablePackageData() {
    item_index = 0;
    item_count = 0;
}

// IDA_EA: 0x827EED0
// IDA_NAME: _ZN22STStackablePackageDataD2Ev
// DEMANGLED: STStackablePackageData::~STStackablePackageData()
STStackablePackageData::~STStackablePackageData() {
}

// IDA_EA: 0x891BCCC
// IDA_NAME: _ZN17StackableItemDataC2Ev
// DEMANGLED: StackableItemData::StackableItemData(void)
StackableItemData::StackableItemData() {
    clear();
}

// IDA_EA: 0x891BCE0
// IDA_NAME: _ZN17StackableItemData5clearEv
// DEMANGLED: StackableItemData::clear(void)
StackableItemData* StackableItemData::clear() {
    item_index = -1;
    item_count = 0;
    return this;
}

// IDA_EA: 0x8935C36
// IDA_NAME: _ZN17StackableItemDataD2Ev
// DEMANGLED: StackableItemData::~StackableItemData()
StackableItemData::~StackableItemData() {
}
