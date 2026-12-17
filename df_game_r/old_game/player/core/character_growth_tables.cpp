#include "old_game/player/core/character_growth_tables.h"

#include "common/config.h"
#include "old_game/player/core/character_script_growth_data.h"

#include <algorithm>
#include <cstddef>
#include <cstring>


typedef char STSecondGrowTypeInfo_Size_Must_Be_0xc0[
    (sizeof(STSecondGrowTypeInfo) == 0xc0) ? 1 : -1];
struct CCharacterLayoutProbe {
    enum {
        kLegacyPrefixSize = offsetof(CCharacter, max_grow_count_)
    };
};
typedef char CCharacter_Legacy_Prefix_Must_Be_0x7dc[
    (CCharacterLayoutProbe::kLegacyPrefixSize == 0x7dc) ? 1 : -1];
typedef char CCharacter_Size_Must_Be_0x9ac[
    (sizeof(CCharacter) == 0x9ac) ? 1 : -1];
typedef char CCharacList_Size_Must_Be_0x7dbc[
    (sizeof(CCharacList) == 0x7dbc) ? 1 : -1];

namespace {

// CCharacter::set_data copies the 0x52-byte public-stat prefix of each
// STRDCharacterStatus. The trailing raw_52/raw_53 fields are not part of
// _Additioal_info: raw_52 is copied separately into CCharacter's flag bytes,
// while raw_53 is deliberately not consumed by the original routine.
void CopyAdditionalInfo(_Additioal_info& destination,
                        const STRDCharacterStatus& source) {
    destination.max_hp = source.raw_00;
    destination.max_mp = source.raw_04;
    destination.physical_attack = source.raw_08;
    destination.physical_defense = source.raw_0a;
    destination.magical_attack = source.raw_0c;
    destination.magical_defense = source.raw_0e;
    for (int index = 0; index <= 3; ++index) {
        destination.element_resist[index] =
            static_cast<uint16_t>(source.four_values[index]);
    }
    for (int index = 0; index <= 16; ++index) {
        destination.spec_property[index] =
            static_cast<uint16_t>(source.seventeen_values[index]);
    }
    destination.inventory_weight = static_cast<int32_t>(source.raw_3a);
    destination.hp_regen_speed = source.raw_3e;
    destination.mp_regen_speed = source.raw_40;
    destination.move_speed = source.raw_42;
    destination.attack_speed = source.raw_46;
    destination.cast_speed = source.raw_48;
    destination.hit_recovery = source.raw_4a;
    destination.jump_power = source.raw_4c;
    destination.character_weight = static_cast<int32_t>(source.raw_4e);
}

int GetWeaponPolicyIndex(int first_grow_type) {
    if (first_grow_type == 0) {
        return 0;
    }
    // The recovered growth tables keep script [growtype N] at N, while the
    // runtime's class values 1..N consume table slots 2..N+1.  Support and
    // usable-weapon policy follows that same official +1 mapping.
    return first_grow_type >= 1 && first_grow_type <= 5
               ? first_grow_type + 1
               : -1;
}

bool ContainsInt(const std::vector<int>& values, int value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

}  // namespace

// IDA_EA: 0x8373934
// IDA_NAME: _ZN20STSecondGrowTypeInfoC2Ev
// DEMANGLED: STSecondGrowTypeInfo::STSecondGrowTypeInfo(void)
STSecondGrowTypeInfo::STSecondGrowTypeInfo()
    : status(),
      skill_values() {
    clear();
}

// IDA_EA: 0x8376324
// IDA_NAME: _ZN20STSecondGrowTypeInfoD2Ev
// DEMANGLED: STSecondGrowTypeInfo::~STSecondGrowTypeInfo()
STSecondGrowTypeInfo::~STSecondGrowTypeInfo() {}

// IDA_EA: 0x8373A1E
// IDA_NAME: _ZN20STSecondGrowTypeInfo5clearEv
// DEMANGLED: STSecondGrowTypeInfo::clear(void)
void* STSecondGrowTypeInfo::clear() {
    for (int index = 0; index <= 1; ++index) {
        status[index].clear();
        skill_values[index].clear();
    }
    return std::memset(grow_flags, 0, sizeof(grow_flags));
}

// IDA_EA: 0x834828C
// IDA_NAME: _ZN10CCharacterC2Ev
// DEMANGLED: CCharacter::CCharacter(void)
CCharacter::CCharacter()
    : base_status_(),
      first_grow_skills_(),
      second_grow_infos_(),
      grow_type_weapon_policies_() {
    clear();
}

// IDA_EA: 0x834842A
// IDA_NAME: _ZN10CCharacterD2Ev
// DEMANGLED: CCharacter::~CCharacter()
CCharacter::~CCharacter() {
    destroy();
}

// IDA_EA: 0x834852E
// IDA_NAME: _ZN10CCharacter5clearEv
// DEMANGLED: CCharacter::clear(void)
bool CCharacter::clear() {
    base_status_[0].clear();
    for (int index = 0; index <= 5; ++index) {
        base_status_[index + 1].clear();
    }

    bool result = false;
    for (int index = 0;; ++index) {
        result = index <= 6;
        if (index > 6) {
            break;
        }

        first_grow_skills_[index].clear();
        second_grow_infos_[index].clear();
    }

    start_town_ = 0;
    max_grow_count_ = 0;
    std::fill(class_change_quest_rewards_,
              class_change_quest_rewards_ + 4,
              UINT32_MAX);
    std::fill(awakening_quest_rewards_,
              awakening_quest_rewards_ + 4,
              UINT32_MAX);
    std::fill(second_awakening_quest_rewards_,
              second_awakening_quest_rewards_ + 4,
              UINT32_MAX);
    std::fill(awakening_skill_indices_,
              awakening_skill_indices_ + 8,
              UINT32_MAX);
    std::fill(second_awakening_skill_indices_,
              second_awakening_skill_indices_ + 16,
              UINT32_MAX);
    for (int index = 0; index < 7; ++index) {
        grow_type_weapon_policies_[index].clear();
    }
    dash_attack_x_velocity_ = 0;
    dash_attack_x_minimum_velocity_ = 0;

    return result;
}

// IDA_EA: 0x83485C4
// IDA_NAME: _ZN10CCharacter7destroyEv
// DEMANGLED: CCharacter::destroy(void)
bool CCharacter::destroy() {
    return clear();
}

// IDA_EA: 0x83485D8
// IDA_NAME: _ZNK10CCharacter28get_give_skill_firstGrowtypeEiRSt6vectorISt4pairIiiESaIS2_EE
// DEMANGLED: CCharacter::get_give_skill_firstGrowtype(int,std::vector<std::pair<int,int>,std::allocator<std::pair<int,int>>> &)const
int CCharacter::get_give_skill_firstGrowtype(
    int charac_job,
    std::vector<std::pair<int, int> >& skill_values) const {
    if (charac_job < 0 || charac_job > 5) {
        return 0;
    }

    const std::vector<std::pair<int, int> >& source =
        first_grow_skills_[charac_job + 1u];
    for (std::vector<std::pair<int, int> >::const_iterator iter =
             source.begin();
         iter != source.end(); ++iter) {
        skill_values.push_back(*iter);
    }
    return 1;
}

// IDA_EA: 0x8348694
// IDA_NAME: _ZNK10CCharacter29get_give_skill_secondGrowtypeEiiRSt6vectorISt4pairIiiESaIS2_EE
// DEMANGLED: CCharacter::get_give_skill_secondGrowtype(int,int,std::vector<std::pair<int,int>,std::allocator<std::pair<int,int>>> &)const
int CCharacter::get_give_skill_secondGrowtype(
    int charac_job, int second_grow_type,
    std::vector<std::pair<int, int> >& skill_values) const {
    if (charac_job < 0 || charac_job > 5) {
        return 0;
    }
    if (second_grow_type <= 0 || second_grow_type > 2) {
        return 1;
    }

    const std::vector<std::pair<int, int> >& source =
        second_grow_infos_[charac_job + 1u]
            .skill_values[second_grow_type - 1];
    for (std::vector<std::pair<int, int> >::const_iterator iter =
             source.begin(); iter != source.end(); ++iter) {
        skill_values.push_back(*iter);
    }
    return 1;
}

// IDA_EA: 0x8348798
// IDA_NAME: _ZNK10CCharacter14get_give_skillEiiRSt6vectorISt4pairIiiESaIS2_EEj
// DEMANGLED: CCharacter::get_give_skill(int,int,std::vector<std::pair<int,int>,std::allocator<std::pair<int,int>>> &,unsigned int)const
int CCharacter::get_give_skill(
    int charac_job, int second_grow_type,
    std::vector<std::pair<int, int> >& skill_values,
    unsigned int grow_stage) const {
    if (grow_stage != 0u) {
        if (grow_stage == 1u) {
            return get_give_skill_firstGrowtype(charac_job, skill_values);
        }
        if (grow_stage == 2u) {
            return get_give_skill_secondGrowtype(charac_job, second_grow_type,
                                                 skill_values);
        }
        return 0;
    }

    get_give_skill_firstGrowtype(charac_job, skill_values);
    // Full-tree rebuild/reset paths need every attained awakening stage.
    // Stage-specific transition callers still use grow_stage=2 and receive
    // only the newly attained stage, avoiding duplicate transition packets.
    for (int stage = 1; stage <= second_grow_type; ++stage) {
        if (get_give_skill_secondGrowtype(charac_job, stage,
                                          skill_values) != 1) return 0;
    }
    return 1;
}

// IDA_EA: 0x834883E
// IDA_NAME: _ZNK10CCharacter17get_growtype_statEii
// DEMANGLED: CCharacter::get_growtype_stat(int,int)const
_Additioal_info* CCharacter::get_growtype_stat(
    int charac_job, int grow_type) const {
    if (charac_job > 5 || grow_type > 2) {
        return 0;
    }
    if (grow_type != 0) {
        return const_cast<_Additioal_info*>(
            &second_grow_infos_[charac_job].status[grow_type - 1]);
    }
    return const_cast<_Additioal_info*>(&base_status_[charac_job + 1]);
}

// IDA_EA: 0x8348894
// IDA_NAME: _ZN10CCharacter8set_dataEP17STCharacterScript
// DEMANGLED: CCharacter::set_data(STCharacterScript *)
bool CCharacter::set_data(STCharacterScript* script) {
    if (!script || script->max_grow_count_ < 0 ||
        script->max_grow_count_ > 4) {
        return false;
    }
    for (int n6 = 0; n6 <= 6; ++n6) {
        CopyAdditionalInfo(base_status_[n6], script->growtype_status_[n6]);
        script_status_flags_[n6] = script->growtype_status_[n6].raw_52;
        first_grow_skills_[n6] = script->give_skills_[n6];
    }
    start_town_ = script->start_town_ > 0 && script->start_town_ < 256
                      ? static_cast<uint8_t>(script->start_town_)
                      : 0;
    max_grow_count_ = script->max_grow_count_;
    std::copy(script->class_change_quest_rewards_,
              script->class_change_quest_rewards_ + 4,
              class_change_quest_rewards_);
    std::copy(script->awakening_quest_rewards_,
              script->awakening_quest_rewards_ + 4,
              awakening_quest_rewards_);
    std::copy(script->second_awakening_quest_rewards_,
              script->second_awakening_quest_rewards_ + 4,
              second_awakening_quest_rewards_);
    std::copy(script->awakening_skill_indices_,
              script->awakening_skill_indices_ + 8,
              awakening_skill_indices_);
    std::copy(script->second_awakening_skill_indices_,
              script->second_awakening_skill_indices_ + 16,
              second_awakening_skill_indices_);
    for (int index = 0; index < 7; ++index) {
        grow_type_weapon_policies_[index] =
            script->grow_type_weapon_policies_[index];
    }
    dash_attack_x_velocity_ = script->dash_attack_x_velocity_;
    dash_attack_x_minimum_velocity_ =
        script->dash_attack_x_minimum_velocity_;

    for (int n6_1 = 0; n6_1 <= 6; ++n6_1) {
        for (int i = 0; i <= 1; ++i) {
            CopyAdditionalInfo(second_grow_infos_[n6_1].status[i],
                               script->second_grow_type_data_[n6_1].status[i]);
            second_grow_infos_[n6_1].skill_values[i] =
                script->second_grow_type_data_[n6_1].skill_values[i];
        }
    }
    return true;
}

bool CCharacter::is_valid_first_grow_type(int first_grow_type) const {
    return first_grow_type >= 0 && first_grow_type <= max_grow_count_;
}

uint32_t CCharacter::get_class_change_quest_reward(
    int first_grow_type) const {
    return first_grow_type >= 1 && first_grow_type <= max_grow_count_
               ? class_change_quest_rewards_[first_grow_type - 1]
               : UINT32_MAX;
}

uint32_t CCharacter::get_awakening_quest_reward(
    int first_grow_type,
    int awakening_stage) const {
    if (first_grow_type < 1 || first_grow_type > max_grow_count_) {
        return UINT32_MAX;
    }
    if (awakening_stage == 1) {
        return awakening_quest_rewards_[first_grow_type - 1];
    }
    if (awakening_stage == 2) {
        return second_awakening_quest_rewards_[first_grow_type - 1];
    }
    return UINT32_MAX;
}

bool CCharacter::get_awakening_skill_indices(
    int first_grow_type,
    int awakening_stage,
    std::vector<int>& skill_indices) const {
    if (first_grow_type < 1 || first_grow_type > max_grow_count_) {
        return false;
    }
    const uint32_t* values = 0;
    int count = 0;
    if (awakening_stage == 1) {
        values = awakening_skill_indices_ + (first_grow_type - 1) * 2;
        count = 2;
    } else if (awakening_stage == 2) {
        values = second_awakening_skill_indices_ +
                 (first_grow_type - 1) * 4;
        count = 4;
    } else {
        return false;
    }
    for (int index = 0; index < count; ++index) {
        if (values[index] != UINT32_MAX) {
            skill_indices.push_back(static_cast<int>(values[index]));
        }
    }
    return true;
}

bool CCharacter::can_use_support_weapon(int first_grow_type) const {
    const int index = GetWeaponPolicyIndex(first_grow_type);
    return index >= 0 && grow_type_weapon_policies_[index].support_weapon_use;
}

bool CCharacter::is_support_weapon_visible(int first_grow_type) const {
    const int index = GetWeaponPolicyIndex(first_grow_type);
    return index >= 0 &&
           grow_type_weapon_policies_[index].support_weapon_visible;
}

bool CCharacter::is_support_weapon_sub_type_allowed(
    int first_grow_type,
    int sub_type) const {
    const int index = GetWeaponPolicyIndex(first_grow_type);
    if (index < 0 || sub_type < 0 ||
        !grow_type_weapon_policies_[index].support_weapon_use) {
        return false;
    }
    const STCharacterGrowTypeWeaponPolicy& policy =
        grow_type_weapon_policies_[index];
    // Knight declares an empty block: the support item prototype/catalog
    // supplies its subtype.  A nonempty block is an explicit allow-list.
    return !policy.has_support_weapon_sub_types ||
           policy.support_weapon_sub_types.empty() ||
           ContainsInt(policy.support_weapon_sub_types, sub_type);
}

bool CCharacter::is_weapon_sub_type_allowed(int first_grow_type,
                                            int sub_type) const {
    const int index = GetWeaponPolicyIndex(first_grow_type);
    if (index < 0 || sub_type < 0) {
        return false;
    }
    const STCharacterGrowTypeWeaponPolicy& policy =
        grow_type_weapon_policies_[index];
    return !policy.has_usable_weapon_sub_types ||
           ContainsInt(policy.usable_weapon_sub_types, sub_type);
}

const std::vector<STCharacterSupportWeaponApplyOption>*
CCharacter::get_support_weapon_apply_options(int first_grow_type) const {
    const int index = GetWeaponPolicyIndex(first_grow_type);
    if (index < 0 ||
        !grow_type_weapon_policies_[index].support_weapon_use ||
        !grow_type_weapon_policies_[index].has_support_weapon_apply_options) {
        return 0;
    }
    return &grow_type_weapon_policies_[index]
                .support_weapon_apply_options;
}

bool CCharacter::should_apply_support_weapon_item_options(
    int first_grow_type) const {
    const int index = GetWeaponPolicyIndex(first_grow_type);
    return index >= 0 &&
           grow_type_weapon_policies_[index].support_weapon_use &&
           !grow_type_weapon_policies_[index]
                .support_weapon_not_apply_item_option;
}

int CCharacter::get_dash_attack_x_velocity() const {
    return dash_attack_x_velocity_;
}

int CCharacter::get_dash_attack_x_minimum_velocity() const {
    return dash_attack_x_minimum_velocity_;
}

// IDA_EA: 0x83493EA
// IDA_NAME: _ZN11CCharacListC2Ev
// DEMANGLED: CCharacList::CCharacList(void)
CCharacList::CCharacList()
    : characters_() {}

// IDA_EA: 0x834945E
// IDA_NAME: _ZN11CCharacListD2Ev
// DEMANGLED: CCharacList::~CCharacList()
CCharacList::~CCharacList() {
    destroy();
}

// IDA_EA: 0x83494DA
// IDA_NAME: _ZN11CCharacList7destroyEv
// DEMANGLED: CCharacList::destroy(void)
bool CCharacList::destroy() {
    bool result = false;
    for (int index = 0;; ++index) {
        result = index < oldsrv::config::kCharacterJobCount;
        if (index >= oldsrv::config::kCharacterJobCount) {
            break;
        }
        characters_[index].destroy();
    }
    return result;
}
