#include "old_game/activity/schedule/cn12_jumping_creation_profile.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/play_info_public_abi.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/db/character/create_charac_payload.h"
#include "old_game/player/core/character_growth_tables.h"
#include "old_game/progression/skill/create_character_skill_abi.h"
#include "old_game/progression/skill/skill_runtime.h"

#include <cstring>
#include <utility>
#include <vector>

namespace cn12_jumping_creation {
namespace {
bool profile_initialized=false;
bool profile_ready=false;
bool RuleToken(DNFLEX_TOKEN type,const char*text,int value){
    int n=0;float f=0;std::string s;const DNFLEX_TOKEN got=ScanAll(&n,&f,&s);
    return got==type&&(text?s==text:n==value);
}

static_assert(kProfileJobCount == oldsrv::config::kCharacterJobCount,
              "review jumping job policy when native job domain changes");
static_assert(sizeof(SIG_CREATE_CHARAC) == 0x5cdcu,
              "jumping must not change the legacy create ABI");
static_assert(sizeof(((SIG_CREATE_CHARAC*)0)->skill_slot) ==
                  kInitialSkillSlots * sizeof(_Mastered_skill),
              "native skill tree must match the profile projection");

typedef std::vector<std::pair<int, int> > InitialSkills;

bool ValidateInitialSkills(const CDataManager& manager, int job,
                           const InitialSkills& skills) {
    // Missing or unrepresentable script entries must not be silently skipped
    // by the legacy void addSkillOnCreateCharacter function.
    if (skills.empty() || skills.size() > 198u) return false;
    for (InitialSkills::const_iterator it = skills.begin(); it != skills.end(); ++it) {
        if (it->first <= 0 || it->first > UINT8_MAX ||
            it->second <= 0 || it->second > INT8_MAX) return false;
        const CSkill* skill = manager.find_skill(job, it->first);
        if (!skill || skill->get_group() < 0 || skill->get_group() > 3)
            return false;
    }
    return true;
}

bool HasAllInitialSkills(const _Mastered_skill* tree, const InitialSkills& source) {
    size_t populated = 0;
    for (size_t slot = 0; slot < kInitialSkillSlots; ++slot) {
        if (tree[slot].skill_index) ++populated;
        else if (tree[slot].skill_level != 0) return false;
    }
    if (populated != source.size()) return false;
    // Count pairs rather than assuming every class has the same slot layout.
    // This also detects truncation or exhaustion of a single skill group.
    for (InitialSkills::const_iterator it = source.begin(); it != source.end(); ++it) {
        size_t expected = 0;
        size_t actual = 0;
        for (InitialSkills::const_iterator other = source.begin();
             other != source.end(); ++other)
            if (*other == *it) ++expected;
        for (size_t slot = 0; slot < kInitialSkillSlots; ++slot)
            // The current field is uint8_t. Keep the comparison explicitly
            // unsigned because the legacy writer casts its input to char.
            if (static_cast<uint8_t>(tree[slot].skill_index) ==
                    static_cast<uint8_t>(it->first) &&
                tree[slot].skill_level == it->second) ++actual;
        if (actual != expected) return false;
    }
    return true;
}

void ProjectStats(const _Additioal_info& source,
                  CREATE_CHARACTER_INITIAL_STATS& target) {
    target.max_hp = source.max_hp;
    target.max_mp = source.max_mp;
    target.physical_attack = source.physical_attack;
    target.physical_defense = source.physical_defense;
    target.magical_attack = source.magical_attack;
    target.magical_defense = source.magical_defense;
    for (size_t i = 0; i < 4u; ++i) target.element_resist[i] = source.element_resist[i];
    for (size_t i = 0; i < 17u; ++i) target.spec_property[i] = source.spec_property[i];
    target.inventory_weight = source.inventory_weight;
    target.hp_regeneration = source.hp_regen_speed;
    target.mp_regeneration = source.mp_regen_speed;
    target.move_speed = source.move_speed;
    target.attack_speed = source.attack_speed;
    target.cast_speed = source.cast_speed;
    target.hit_recovery = source.hit_recovery;
    target.jump = source.jump_power;
    target.character_weight = source.character_weight;
}

}  // namespace

bool InitializeProfile(){
    if(profile_initialized)return profile_ready;
    profile_initialized=true;
    if(!loadRDARScriptFile("Event/","JumpingCharacter.evt"))return false;
    profile_ready=
        RuleToken(DNF_TOK_TYPE,"[creatable count]",0)&&RuleToken(DNF_TOK_DECIMAL,0,1)&&
        RuleToken(DNF_TOK_TYPE,"[/creatable count]",0)&&
        RuleToken(DNF_TOK_TYPE,"[jumping level]",0)&&RuleToken(DNF_TOK_DECIMAL,0,20)&&
        RuleToken(DNF_TOK_TYPE,"[/jumping level]",0)&&
        RuleToken(DNF_TOK_TYPE,"[disable create charac]",0)&&
        RuleToken(DNF_TOK_STRING,"demonic swordman",0)&&RuleToken(DNF_TOK_STRING,"creator mage",0)&&
        RuleToken(DNF_TOK_TYPE,"[/disable create charac]",0)&&RuleToken(DNF_TOK_EOF,0,0);
    unloadRDARScriptFile();return profile_ready;
}
bool ProfileReady(){return profile_ready;}

bool BuildProfile(SIG_CREATE_CHARAC* payload, CreationExtension* extension) {
    if (!ProfileReady() || !payload || !extension || payload->account_id == 0 ||
        !IsAllowedJob(payload->job) || payload->character_name[0] == '\0' ||
        !std::memchr(payload->character_name, '\0', sizeof(payload->character_name)))
        return false;
    CDataManager* manager = G_CDataManager();
    if (!manager || !manager->get_character_list()) return false;
    const int job = payload->job;
    const CCharacter& character = manager->get_character_list()->characters_[job];
    const _Additioal_info* growth = character.get_growtype_stat(0, 0);
    if (!growth || character.base_status_[0].max_hp == 0 ||
        character.base_status_[0].max_mp == 0 ||
        character.base_status_[0].move_speed == 0) return false;

    const int exp_before = manager->get_level_exp(kProfileLevel - 1);
    const int exp_at = manager->get_level_exp(kProfileLevel);
    const int exp_after = manager->get_level_exp(kProfileLevel + 1);
    if (exp_before < 0 || exp_at <= exp_before || exp_after <= exp_at) return false;
    int32_t sp[kProfileLevel];
    for (int level = 1; level <= kProfileLevel; ++level)
        sp[level - 1] = manager->GetSpAtLevelUp(level);
    CreationExtension pending_extension;
    if (!BuildRules(payload->account_id, job, exp_at, sp, &pending_extension))
        return false;

    const InitialSkills& initial_skills = manager->get_initial_character_skills(job);
    if (!ValidateInitialSkills(*manager, job, initial_skills)) return false;
    _Mastered_skill first[kInitialSkillSlots];
    _Mastered_skill second[kInitialSkillSlots];
    std::memset(first, 0, sizeof(first));
    std::memset(second, 0, sizeof(second));
    addSkillOnCreateCharacter(first, job);
    addSkillOnCreateCharacter(second, job);
    if (!HasAllInitialSkills(first, initial_skills) ||
        std::memcmp(first, second, sizeof(first)) != 0) return false;

    _Additioal_info stats;
    stats.clear();  // Nonzero input makes the native repair helper return early.
    // Its int result is a trace/log result, not a success flag. Preconditions
    // above and the complete projected-stat postcondition below decide success.
    (void)global::tools::InitializeCharacStat::initCharacStat(
        stats, payload->character_no, job, kProfileLevel, 0, 0);
    _Additioal_info expected = character.base_status_[0];
    for (int level = 1; level < kProfileLevel; ++level) expected.add(*growth);
    CREATE_CHARACTER_INITIAL_STATS projected;
    CREATE_CHARACTER_INITIAL_STATS expected_projected;
    ProjectStats(stats, projected);
    ProjectStats(expected, expected_projected);
    if (projected.max_hp == 0 || projected.max_mp == 0 ||
        projected.move_speed == 0 ||
        std::memcmp(&projected, &expected_projected, sizeof(projected)) != 0)
        return false;

    // Commit only after every prerequisite and detached projection succeeds.
    // Never replace the whole payload: makeGift already owns all starter items.
    payload->initial_stats = projected;
    std::memcpy(payload->skill_slot, first, sizeof(first));
    std::memcpy(payload->skill_slot_second, second, sizeof(second));
    payload->remain_sp = pending_extension.sp_first;
    payload->event_character_grow_type = 0;
    *extension = pending_extension;
    return true;
}

}  // namespace cn12_jumping_creation
