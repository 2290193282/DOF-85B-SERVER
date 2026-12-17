#ifndef OLDSRV_CHARACTER_SELECT_CHARACTER_SCRIPT_GROWTH_DATA_H_
#define OLDSRV_CHARACTER_SELECT_CHARACTER_SCRIPT_GROWTH_DATA_H_

#include <stdint.h>

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "old_game/player/core/character_misc_data.h"
#include "old_game/player/core/character_status_data.h"


// IDA unit: 04_character_select_create/STCharacterScript/ActiveActionFileSet.
// Old i386 size: 0x40.
struct STCharacterScriptActiveActionFileSet {
    std::string waiting_action_;
    std::string move_action_;
    std::string dash_action_;
    std::string sit_action_;
    std::string damage_action_1_;
    std::string damage_action_2_;
    std::string down_action_;
    std::string overturn_action_;
    std::string jump_action_;
    std::string jumpattack_action_;
    std::vector<std::string> attack_actions_;
    std::vector<std::string> etc_actions_;
};

// IDA unit: 04_character_select_create/STCharacterScript/WeaponInfo.
// Old i386 size: 0x34.
struct STCharacterScriptWeaponInfo {
    std::vector<std::string> attack_files_;
    int hit_type_;
    uint8_t blood_effect_;
    uint8_t alignment_padding_11_[3];
    int hit_count_;
    float hit_value_18_;
    float hit_value_1c_;
    float hit_value_20_;
    float skill_values_[4];
};

// IDA unit: 04_character_select_create/STCharacterScript/_ComboInfo.
// Old i386 size: 0x3c.
struct STCharacterScriptComboInfo {
    std::map<int, int> first_;
    std::map<int, int> second_;
    std::vector<int> values_;
};

// Character-script support-weapon option kinds.  These are the complete
// DNF12 CN vocabulary observed in the registered character scripts.  Keeping
// the script string out of the runtime owner makes option publication typed
// and prevents a misspelt attribute from becoming an inert policy row.
enum CharacterSupportWeaponOptionType {
    CHARACTER_SUPPORT_WEAPON_PHYSICAL_ATTACK = 0,
    CHARACTER_SUPPORT_WEAPON_MAGICAL_ATTACK = 1,
    CHARACTER_SUPPORT_WEAPON_PHYSICAL_DEFENSE = 2,
    CHARACTER_SUPPORT_WEAPON_MAGICAL_DEFENSE = 3,
    CHARACTER_SUPPORT_WEAPON_EQUIPMENT_PHYSICAL_ATTACK = 4,
    CHARACTER_SUPPORT_WEAPON_EQUIPMENT_MAGICAL_ATTACK = 5,
    CHARACTER_SUPPORT_WEAPON_SEPARATE_ATTACK = 6,
    CHARACTER_SUPPORT_WEAPON_PHYSICAL_ABSOLUTE_DAMAGE = 7,
    CHARACTER_SUPPORT_WEAPON_MAGICAL_ABSOLUTE_DAMAGE = 8,
    CHARACTER_SUPPORT_WEAPON_ANTIEVIL = 9,
    CHARACTER_SUPPORT_WEAPON_OPTION_COUNT = 10
};

struct STCharacterSupportWeaponApplyOption {
    int option_type;
    int minimum_value;
    int maximum_value;
};

// One policy belongs to one script growth context.  The boolean presence
// fields are distinct from the vectors because the target intentionally uses
// empty subtype/apply-option blocks for Knight; absence and an empty declared
// policy therefore are not interchangeable.
struct STCharacterGrowTypeWeaponPolicy {
    STCharacterGrowTypeWeaponPolicy();

    void clear();

    uint8_t support_weapon_use;
    uint8_t support_weapon_visible;
    uint8_t support_weapon_not_apply_item_option;
    uint8_t has_support_weapon_sub_types;
    uint8_t has_support_weapon_apply_options;
    uint8_t has_usable_weapon_sub_types;
    uint8_t alignment_padding_06[2];
    std::vector<int> support_weapon_sub_types;
    std::vector<STCharacterSupportWeaponApplyOption>
        support_weapon_apply_options;
    std::vector<int> usable_weapon_sub_types;
};

// IDA unit: 04_character_select_create/STCharacterScript. Old i386 size:
// 0xc1c. Every non-trivial subobject below is constructed and destroyed by
// the original C2/D2; fields deliberately omitted from Clear() must retain
// their original persistence across imports.
struct STCharacterScript {
    STCharacterScript();
    ~STCharacterScript();

    int Clear();

    static int naExpTable[200];
    static int pvpPrices_[200];

    struct STSecondGrowTypeData {
        STSecondGrowTypeData();
        ~STSecondGrowTypeData();

        bool clear();

        STRDCharacterStatus status[2];
        std::vector<std::pair<int, int> > skill_values[2];
        CharacterEtcStats etc_stats[2];
    };

    int character_job_;
    std::string growtype_names_[6];
    int width_;
    int height_;
    STRDCharacterStatus growtype_status_[7];
    uint8_t alignment_padding_285_[3];
    std::vector<std::pair<int, int> > give_skills_[7];
    CharacterEtcStats etc_stats_[7];
    std::string awakening_names_[6][2];
    STSecondGrowTypeData second_grow_type_data_[7];

    int jump_speed_;
    std::string waiting_motion_;
    std::string move_motion_;
    std::string sit_motion_;
    std::string damage_motion_1_;
    std::string damage_motion_2_;
    std::string down_motion_;
    std::string overturn_motion_;
    std::string jump_motion_;
    std::string jumpattack_motion_;
    std::string rest_motion_;
    std::string simple_rest_motion_;
    std::string simple_move_motion_;
    std::string throw_motion_1_1_;
    std::string throw_motion_2_1_;
    std::string throw_motion_3_1_;
    std::string throw_motion_4_1_;
    std::string throw_motion_1_2_;
    std::string throw_motion_2_2_;
    std::string throw_motion_3_2_;
    std::string throw_motion_4_2_;
    std::string dash_motion_;
    std::string dashattack_motion_;
    std::string getitem_motion_;
    std::string buff_motion_;
    std::string back_motion_;
    std::vector<std::string> ghost_motion_;
    std::vector<std::string> attack_motion_;
    std::vector<std::string> etc_motion_;
    STCharacterScriptActiveActionFileSet active_actions_;
    std::string last_action_;
    std::string proc_action_;
    std::string jumpattack_info_;
    std::string dashattack_info_;
    std::vector<std::string> attack_info_;
    std::vector<std::string> etc_attack_info_;
    std::vector<STCharacterScriptWeaponInfo> weapon_infos_;
    std::string source_full_path_;
    int start_town_;
    float field_bd8_;
    std::string source_filename_;
    STCharacterScriptComboInfo combo_info_;

    // DNF12 append-only owner.  Every byte before this member remains the
    // recovered 0xc1c STCharacterScript prefix.
    int max_grow_count_;
    uint32_t class_change_quest_rewards_[4];
    uint32_t awakening_quest_rewards_[4];
    uint32_t second_awakening_quest_rewards_[4];
    uint32_t awakening_skill_indices_[8];
    uint32_t second_awakening_skill_indices_[16];
    STCharacterGrowTypeWeaponPolicy grow_type_weapon_policies_[7];
    int dash_attack_x_velocity_;
    int dash_attack_x_minimum_velocity_;
};


#endif  // OLDSRV_CHARACTER_SELECT_CHARACTER_SCRIPT_GROWTH_DATA_H_
