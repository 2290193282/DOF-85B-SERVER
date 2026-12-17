#include "old_game/player/core/cuser.h"

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <utility>
#include <vector>

#include "common/manager/data_manager.h"
#include "old_game/progression/skill/create_character_skill_abi.h"
#include "common/manager/global_data.h"
#include "old_game/social/guild/guild_server_proxy_abi.h"
#include "common/manager/history_log_abi.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/skill/db_request_charac_skill_info.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/progression/skill/skill_changer_runtime.h"
#include "old_game/progression/skill/skill_command_response_protocol.h"
#include "old_game/progression/skill/skill_runtime.h"
#include "old_game/player/core/character_growth_tables.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace {

ENUM_SKILL_TREE_KIND SkillPointTree(ENUM_SKILL_TREE_KIND skill_tree) {
    return (skill_tree == ENUM_SKILL_TREE_CURRENT ||
            skill_tree == ENUM_SKILL_TREE_0)
               ? ENUM_SKILL_TREE_SFP_0
               : ENUM_SKILL_TREE_SFP_1;
}

uint8_t BuySkillErrorCode(int result) {
    switch (result) {
        case -6: return 92u;
        case -5: return 91u;
        case -4: return 1u;
        case -3: return 18u;
        case -2: return 22u;
        case -1: return 21u;
        default: return 1u;
    }
}

bool ApplyGrowthGiveSkills(CUser* user,
                           SkillSlot* skills,
                           ENUM_SKILL_TREE_KIND skill_tree,
                           unsigned int grow_stage,
                           int log_line) {
    std::vector<std::pair<int, int> > give_skills;
    CCharacList* const characters = G_CDataManager()->get_character_list();
    const int charac_job = user->get_charac_job();
    if (!characters->characters_[charac_job].get_give_skill(
            user->getCurCharFirstGrowType(),
            user->getCurCharSecondGrowType(),
            give_skills,
            grow_stage)) {
        return false;
    }
    NormalizeAutomaticGiveSkillLevels(
        user, charac_job, user->getCurCharFirstGrowType(),
        user->getCurCharSecondGrowType(), give_skills);

    for (std::vector<std::pair<int, int> >::const_iterator it =
             give_skills.begin();
         it != give_skills.end();
         ++it) {
        const int skill_index = it->first;
        const int skill_level = it->second;
        CSkill* const skill =
            G_CDataManager()->find_skill(charac_job, skill_index);
        if (!skill) {
            LogManager::logFormat(
                1,
                "user.cpp",
                "bool CUser::master_new_skills(_Mastered_skill*, ENUM_SKILL_TREE_KIND)",
                log_line,
                "G_CDataManager()->find_skill( %d, %d )",
                charac_job,
                skill_index);
            return false;
        }

        if (skills->get_skillslot_no(skill_index,
                                     skill->get_group(),
                                     skill_tree,
                                     true) < 0) {
            skills->growtype_skill(charac_job,
                                   skill_index,
                                   skill_level,
                                   skill_tree);
        }
    }
    return true;
}

}  // namespace

// IDA_EA: 0x866BCE8
// IDA_NAME: _ZN5CUser15init_skill_treeE20ENUM_SKILL_TREE_KIND
// DEMANGLED: CUser::init_skill_tree(ENUM_SKILL_TREE_KIND)
void CUser::init_skill_tree(ENUM_SKILL_TREE_KIND skill_tree) {
    if (!getCurCharacR()) {
        return;
    }

    SkillSlot* const skills = getCurCharacSkillW();
    skills->clear_all_skills(skill_tree);
    skills->set_parent(this);
    addSkillOnCreateCharacter(skills->get_mastered_skill_tree(skill_tree),
                              get_charac_job());

    std::vector<std::pair<int, int> > give_skills;
    CCharacList* const character_list = G_CDataManager()->get_character_list();
    CCharacter* const character =
        &character_list->characters_[get_charac_job()];
    if (character->get_give_skill(getCurCharFirstGrowType(),
                                  getCurCharSecondGrowType(),
                                  give_skills,
                                  0) != 1) {
        LogManager::logFormat(1,
                              "user.cpp",
                              "void CUser::init_skill_tree(ENUM_SKILL_TREE_KIND)",
                              0x5328,
                              "User %s - CUser::init_skill_tree",
                              getCurCharacName());
        return;
    }
    NormalizeAutomaticGiveSkillLevels(
        this, get_charac_job(), getCurCharFirstGrowType(),
        getCurCharSecondGrowType(), give_skills);

    for (std::vector<std::pair<int, int> >::const_iterator it =
             give_skills.begin();
         it != give_skills.end();
         ++it) {
        skills->growtype_skill(get_charac_job(),
                               it->first,
                               it->second,
                               skill_tree);
    }

    // The original has the expert-job type live in the argument register
    // immediately before the call.  Use the proved `GetExpertJobScript(int)`
    // provider rather than inventing the decompiler's apparent no-arg ABI.
    STExpertJobScript* const expert_job =
        G_CDataManager()->GetExpertJobScript(GetCurCharacExpertJobType());
    if (expert_job) {
        for (std::vector<std::pair<int, int> >::const_iterator it =
                 expert_job->unknown_exp_pairs.begin();
             it != expert_job->unknown_exp_pairs.end();
             ++it) {
            const int expert_level =
                GetCurExpertJobLevel(GetCurCharacExpertJobExp());
            // 0x866BF76 hard-codes normal tree 1 here, irrespective of
            // `skill_tree`.
            skills->growtype_skill(get_charac_job(),
                                   it->first,
                                   expert_level,
                                   ENUM_SKILL_TREE_1);
        }
    }

    WongWork::CSkillChanger skill_changer;
    const int changer_target =
        (skill_tree == ENUM_SKILL_TREE_CURRENT ||
         skill_tree == ENUM_SKILL_TREE_0)
            ? 1
            : 2;
    skill_changer.SkillInitialize(this, changer_target, false);
}

// IDA_EA: 0x867B51C
// IDA_NAME: _ZN5CUser13SetSkillLevelEii
// DEMANGLED: CUser::SetSkillLevel(int,int)
int CUser::SetSkillLevel(int skill_index, int requested_level) {
    if (IsGameMasterMode() != 1 || !getCurCharacR())
        return 0;

    const int charac_job = get_charac_job();
    CSkill* const skill = G_CDataManager()->find_skill(charac_job,
                                                        skill_index);
    if (!skill)
        return 0;

    const int first_grow_type = static_cast<int>(
        static_cast<int8_t>(getCurCharFirstGrowType()));
    const int second_grow_type = static_cast<int>(getCurCharSecondGrowType());
    int maximum_level = 0;
    if (second_grow_type > 0) {
        maximum_level = skill->get_second_growtype_max_level(
            first_grow_type, second_grow_type);
        if (maximum_level == 0)
            maximum_level = skill->get_type_max_level(first_grow_type);
    } else {
        maximum_level = skill->get_type_max_level(first_grow_type);
    }

    const int skill_level = std::max(0, std::min(maximum_level,
                                                  requested_level));
    getCurCharacSkillW()->growtype_skill(
        get_charac_job(),
        skill_index,
        skill_level,
        static_cast<ENUM_SKILL_TREE_KIND>(GetCurCharacSkillTreeIndex()));
    return 1;
}

// IDA_EA: 0x866AFA2
// IDA_NAME: _ZN5CUser16master_new_skillER14stBuySkillInfob
// DEMANGLED: CUser::master_new_skill(stBuySkillInfo &,bool)
void CUser::master_new_skill(stBuySkillInfo& skill_info, bool legacy_flag) {
    (void)legacy_flag;

    const unsigned int requested_skill = skill_info.skill_index;
    int result = -1;
    int learned_guild_skill_level = 0;
    int guild_gold_cost = 0;
    short guild_skill_point = 0;
    const bool guild_skill = requested_skill > 0xc7u &&
                             requested_skill <= 0xd0u;
    const int current_tree = GetCurCharacSkillTreeIndex();
    const ENUM_SKILL_TREE_KIND normal_tree =
        (current_tree == -1 || current_tree == 0)
            ? ENUM_SKILL_TREE_0
            : ENUM_SKILL_TREE_1;
    const ENUM_SKILL_TREE_KIND special_tree =
        (current_tree == -1 || current_tree == 0)
            ? ENUM_SKILL_TREE_SFP_0
            : ENUM_SKILL_TREE_SFP_1;

    SkillSlot* const live_skills = getCurCharacSkillW();
    if (!live_skills) {
        return;
    }
    SkillSlot owner_snapshot(*live_skills);
    SkillSlot projection(owner_snapshot);
    projection.set_parent(this);
    int points_before = 0;
    int points_after = 0;
    bool special_skill = false;

    if (!guild_skill) {
        if ((current_tree != -1 && current_tree != 0)
                ? skill_info.skill_tree_index != 1u
                : skill_info.skill_tree_index == 1u) {
            return;
        }
        if (projection.backupSkill(normal_tree) != 1) {
            return;
        }
        CSkill* const skill = G_CDataManager()->find_skill(
            get_charac_job(), static_cast<int>(requested_skill));
        special_skill = skill && skill->IsSpecialSkill();
        int* const points = special_skill
            ? projection.get_temp_remain_sfp()
            : projection.get_temp_remain_sp();
        points_before = points ? *points : -1;
        result = projection.try_master_new_skills(
            static_cast<int>(requested_skill),
            get_charac_level(),
            get_charac_job(),
            getCurCharFirstGrowType(),
            getCurCharSecondGrowType(),
            static_cast<int>(skill_info.skill_level_delta));
        points_after = points ? *points : -1;
    } else {
        if (!IsGuildMaster() && !IsSubGuildMaster()) {
            return;
        }

        STGuildDBInfoOnly* const guild = GetGuildDBInfo();
        if (!guild) {
            return;
        }
        result = projection.master_new_guild_skill(
            static_cast<int>(requested_skill),
            get_charac_job(),
            getCurCharFirstGrowType(),
            getCurCharSecondGrowType(),
            *guild,
            getCurCharacMoney(),
            guild_gold_cost,
            learned_guild_skill_level,
            guild_skill_point,
            static_cast<int>(guild->raw_42));
    }

    PacketGuard packet;
    if (result >= 0) {
        const int remaining_sp = guild_skill
            ? live_skills->get_remain_sp_at_index(normal_tree)
            : *projection.get_temp_remain_sp();
        const int remaining_sfp = guild_skill
            ? live_skills->get_remain_sfp_at_index(special_tree)
            : *projection.get_temp_remain_sfp();

        skill_command_response::BuySkillResult response = {};
        if (!guild_skill) {
            response.result_slot = static_cast<uint8_t>(result);
            response.skill_id = static_cast<uint8_t>(requested_skill);
            response.skill_level = static_cast<uint8_t>(
                projection.get_temp_skill_slot()[result].skill_level);
        } else {
            response.result_slot = 0xffu;
            response.skill_id = static_cast<uint8_t>(requested_skill);
            response.skill_level = static_cast<uint8_t>(
                learned_guild_skill_level);
        }

        STSkillCommandData command = {};
        uint8_t command_keys[4] = {};
        response.has_command = findSkillCommandData(
            static_cast<int>(requested_skill), command, true);
        response.command_key_count = response.has_command
            ? static_cast<uint8_t>(command.byte_02)
            : 0u;
        bool valid_projection = response.command_key_count <=
            sizeof(command.command_storage) /
                sizeof(command.command_storage[0]);
        for (size_t command_index = 0u;
             valid_projection &&
             command_index < response.command_key_count;
             ++command_index) {
            command_keys[command_index] = static_cast<uint8_t>(
                command.command_storage[command_index]);
        }
        response.command_keys = command_keys;

        if (valid_projection && remaining_sp >= 0 && remaining_sp <= 0xffff &&
            remaining_sfp >= 0 && remaining_sfp <= 0xffff &&
            skill_command_response::BuildBuySkillSuccess(
                *packet.get(),
                static_cast<uint8_t>(current_tree),
                static_cast<uint16_t>(remaining_sp),
                static_cast<uint16_t>(remaining_sfp),
                &response,
                1u)) {
            // The exact success packet is complete before the owner or guild
            // service can change.  Publish the planned tree once, then expose
            // remote and logging side effects.
            if (!guild_skill) {
                projection.set_parent(this);
                *live_skills = projection;
                if (!live_skills->commit_planned_skill_tree(normal_tree)) {
                    *live_skills = owner_snapshot;
                    return;
                }
            }
            Send(packet);
            if (guild_skill) {
                if (GlobalData::s_guild_proxy_mgr) {
                    CGuildServerProxy* const proxy =
                        GlobalData::s_guild_proxy_mgr->GetServerProxy(
                            static_cast<ENUM_SERVER_GROUP>(GetServerGroup()));
                    if (proxy) {
                        proxy->SendBuyGuildSkill(
                            static_cast<unsigned int>(get_charac_no(-1)),
                            static_cast<unsigned int>(get_charac_guildkey()),
                            static_cast<int>(requested_skill),
                            learned_guild_skill_level,
                            guild_skill_point,
                            static_cast<unsigned int>(guild_gold_cost));
                    }
                }
                CSkill* const skill = G_CDataManager()->find_skill(
                    get_charac_job(), static_cast<int>(requested_skill));
                CUser_history_log(this)->SkillAdd(
                    get_charac_job(), GetCurCharacSkillTreeIndex(),
                    static_cast<int>(requested_skill),
                    learned_guild_skill_level,
                    static_cast<eSkillAddReason>(0));
                if (skill) {
                    makeGuildSkillMessage(skill->getSkillName(),
                                          learned_guild_skill_level);
                }
            } else {
                const int point_cost = points_before - points_after;
                CUser_history_log(this)->SkillAdd(
                    get_charac_job(), GetCurCharacSkillTreeIndex(),
                    static_cast<int>(requested_skill),
                    static_cast<int>(response.skill_level),
                    static_cast<eSkillAddReason>(0));
                if (special_skill) {
                    CUser_history_log(this)->SFPSub(
                        static_cast<int>(special_tree),
                        points_after,
                        point_cost,
                        static_cast<eSPSubReason>(0));
                } else {
                    CUser_history_log(this)->SPSub(
                        static_cast<int>(normal_tree),
                        points_after,
                        point_cost,
                        static_cast<eSPSubReason>(0));
                }
            }
            HistoryLog::WriteLearnSkill(
                history_stream(),
                static_cast<int>(requested_skill),
                static_cast<int>(response.skill_level));
            return;
        }
    } else {
        if (skill_command_response::BuildSkillCommandFailure(
                *packet.get(),
                ENUM_CMDPACKET_BUY_SKILL,
                BuySkillErrorCode(result))) {
            Send(packet);
        }
        return;
    }
    if (skill_command_response::BuildSkillCommandFailure(
            *packet.get(), ENUM_CMDPACKET_BUY_SKILL, 1u)) {
        Send(packet);
    }
}

// IDA_EA: 0x866B53E
// IDA_NAME: _ZN5CUser17master_new_skillsEP15_Mastered_skill20ENUM_SKILL_TREE_KIND
// DEMANGLED: CUser::master_new_skills(_Mastered_skill *,ENUM_SKILL_TREE_KIND)
int CUser::master_new_skills(_Mastered_skill* skill_tree,
                             ENUM_SKILL_TREE_KIND skill_tree_kind) {
    int used_sp = 0;
    int used_sfp = 0;
    getCurCharacSkillR()->calcUsedSP(skill_tree, used_sp, used_sfp);

    const int remain_sp =
        getCurCharacSkillR()->get_remain_sp_at_index(skill_tree_kind);
    getCurCharacSkillW()->set_remain_sp_at_index(
        remain_sp >= used_sp ? remain_sp - used_sp : 0,
        skill_tree_kind);

    const ENUM_SKILL_TREE_KIND sfp_tree = SkillPointTree(skill_tree_kind);
    const int remain_sfp =
        getCurCharacSkillR()->get_remain_sfp_at_index(sfp_tree);
    getCurCharacSkillW()->set_remain_sfp_at_index(
        remain_sfp >= used_sfp ? remain_sfp - used_sfp : 0,
        sfp_tree);

    history_log().SFPSub(
        sfp_tree,
        getCurCharacSkillR()->get_remain_sfp_at_index(sfp_tree),
        used_sfp,
        static_cast<eSPSubReason>(1));
    history_log().SPSub(
        skill_tree_kind,
        getCurCharacSkillR()->get_remain_sp_at_index(skill_tree_kind),
        used_sp,
        static_cast<eSPSubReason>(1));

    getCurCharacSkillW()->set_skill_slot_at_index(
        reinterpret_cast<char*>(skill_tree),
        0x198,
        skill_tree_kind);

    if (G_GameWorld()->IsPvPSkilTreeChannel()) {
        return 1;
    }

    const int second_grow_type = getCurCharSecondGrowType();
    if (second_grow_type) {
        return ApplyGrowthGiveSkills(
                   this,
                   getCurCharacSkillW(),
                   skill_tree_kind,
                   0u,
                   0x52BD)
                   ? 1
                   : 0;
    }

    if (!getCurCharFirstGrowType()) {
        return 1;
    }
    return ApplyGrowthGiveSkills(this,
                                 getCurCharacSkillW(),
                                 skill_tree_kind,
                                 1u,
                                 0x52E0)
               ? 1
               : 0;
}
