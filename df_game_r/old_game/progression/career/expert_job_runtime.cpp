#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/career/expert_job_runtime.h"

#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/gm_accounts_abi.h"
#include "common/manager/server_utility.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/progression/career/character_expert_job.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "old_game/progression/skill/skill_command_combo_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/packet_buf.h"

#include <cstring>
#include <limits.h>
#include <new>
#include <stdint.h>

namespace expert_job {

namespace {

#pragma pack(push, 1)
struct EnchantItemReference {
    stItemPos_t position;
    uint8_t item_id_high_byte;

    int item_id() const {
        return static_cast<int>(
            static_cast<uint32_t>(position.item_space) |
            (static_cast<uint32_t>(position.slot) << 8u) |
            (static_cast<uint32_t>(item_id_high_byte) << 24u));
    }
};

struct MSG_PUT_ITEM_FOR_ENCHANT : MSG_STATIC_COMMAND {
    EnchantItemReference item;
};

struct MSG_TRY_ENCHANT : MSG_STATIC_COMMAND {
    uint32_t recipe_item_id;
    uint8_t reserved_12;
    stItemPos_t item_position;
};
#pragma pack(pop)

static_assert(sizeof(EnchantItemReference) == 0x04u,
              "enchant item reference must stay four bytes");
static_assert(sizeof(MSG_PUT_ITEM_FOR_ENCHANT) == 0x12u,
              "put-enchant request layout drift");
static_assert(sizeof(MSG_TRY_ENCHANT) == 0x16u,
              "try-enchant request layout drift");

}  // namespace

bool CExpertJob::PlanExpertJobExp(CUser* user,
                                  int requested_expert_job_exp,
                                  int& projected_expert_job_exp,
                                  bool& level_up) {
    projected_expert_job_exp = 0;
    level_up = false;
    if (!user || !user->getCurCharacR() || !G_CDataManager() ||
        requested_expert_job_exp < 0) {
        return false;
    }
    STExpertJobScript* const script = G_CDataManager()->GetExpertJobScript(
        user->GetCurCharacExpertJobType());
    STExpertJobEtcScript* const etc_script =
        G_CDataManager()->GetExpertJobEtcScript();
    if (!script || !etc_script || script->expert_job_exp.empty()) {
        return false;
    }

    projected_expert_job_exp = requested_expert_job_exp;
    const int max_exp = static_cast<int>(script->expert_job_exp.back().exp);
    if (projected_expert_job_exp > max_exp) {
        projected_expert_job_exp = max_exp;
    }
    const int current_level =
        user->GetCurExpertJobLevel(user->GetCurCharacExpertJobExp());
    const int requested_level =
        user->GetCurExpertJobLevel(projected_expert_job_exp);
    if (current_level <= 0 || requested_level <= 0 ||
        static_cast<size_t>(current_level) > script->expert_job_exp.size()) {
        return false;
    }

    if (current_level != requested_level) {
        std::map<unsigned char, short>::iterator limit =
            etc_script->expert_job_limit_levels.find(
                static_cast<unsigned char>(requested_level));
        level_up = limit != etc_script->expert_job_limit_levels.end() &&
                   limit->second <= user->get_charac_level();
    } else if (script->isBoundaryExpValue(projected_expert_job_exp) &&
               etc_script->isExpertJobLimitLevel(user->get_charac_level()) &&
               current_level != 11) {
        level_up = true;
    }

    const int boundary_exp = static_cast<int>(
        script->expert_job_exp[current_level - 1].exp);
    if (!level_up && projected_expert_job_exp > boundary_exp) {
        projected_expert_job_exp = boundary_exp;
    }
    return true;
}

namespace {

bool IsPreparedExpertJobPacket(PacketBuf* packet) {
    return packet && packet->is_finallized() &&
           packet->getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool AllocateExpertJobPacket(PacketBuf*& packet) {
    if (packet) return false;
    packet = new (std::nothrow) PacketBuf;
    return packet && packet->clear() != 0;
}

bool SamePreparedPacket(PacketBuf* actual, PacketBuf* expected) {
    return IsPreparedExpertJobPacket(actual) &&
           IsPreparedExpertJobPacket(expected) &&
           actual->get_len() == expected->get_len() &&
           std::memcmp(actual->get_buf_ptr(0), expected->get_buf_ptr(0),
                       static_cast<size_t>(actual->get_len())) == 0;
}

bool SameSkillState(const SkillSlot& actual,
                    const SkillSlot& expected,
                    CUser* owner) {
    const _Mastered_skill* const actual_first = actual.get_skillslot_buf(
        static_cast<ENUM_SKILL_TREE_KIND>(0));
    const _Mastered_skill* const actual_second = actual.get_skillslot_buf(
        static_cast<ENUM_SKILL_TREE_KIND>(1));
    const _Mastered_skill* const expected_first = expected.get_skillslot_buf(
        static_cast<ENUM_SKILL_TREE_KIND>(0));
    const _Mastered_skill* const expected_second = expected.get_skillslot_buf(
        static_cast<ENUM_SKILL_TREE_KIND>(1));
    int actual_sp0 = 0;
    int actual_sp1 = 0;
    int actual_sfp0 = 0;
    int actual_sfp1 = 0;
    int expected_sp0 = 0;
    int expected_sp1 = 0;
    int expected_sfp0 = 0;
    int expected_sfp1 = 0;
    if (actual.parent_ != expected.parent_ ||
        actual.load_striker_skill_ != expected.load_striker_skill_ ||
        actual.selected_skill_tree_index_ !=
            expected.selected_skill_tree_index_ ||
        actual.temporary_remain_sp_ != expected.temporary_remain_sp_ ||
        actual.temporary_remain_sfp_ != expected.temporary_remain_sfp_ ||
        std::memcmp(actual.temporary_tree_, expected.temporary_tree_,
                    sizeof(actual.temporary_tree_)) != 0 ||
        !actual_first || !actual_second || !expected_first ||
        !expected_second ||
        !actual.get_remain_sp(&actual_sp0, &actual_sp1,
                              &actual_sfp0, &actual_sfp1) ||
        !expected.get_remain_sp(&expected_sp0, &expected_sp1,
                                &expected_sfp0, &expected_sfp1) ||
        actual_sp0 != expected_sp0 || actual_sp1 != expected_sp1 ||
        actual_sfp0 != expected_sfp0 || actual_sfp1 != expected_sfp1 ||
        std::memcmp(actual_first, expected_first,
                    sizeof(_Mastered_skill) * 204u) != 0 ||
        std::memcmp(actual_second, expected_second,
                    sizeof(_Mastered_skill) * 204u) != 0) {
        return false;
    }

    SIG_COMBO_SKILL actual_combo;
    SIG_COMBO_SKILL expected_combo;
    std::memset(&actual_combo, 0, sizeof(actual_combo));
    std::memset(&expected_combo, 0, sizeof(expected_combo));
    return actual.getComboSkillSaveData(&actual_combo) == owner &&
           expected.getComboSkillSaveData(&expected_combo) == owner &&
           std::memcmp(&actual_combo, &expected_combo,
                       sizeof(actual_combo)) == 0;
}

bool SameComboSkillState(const SkillSlot& actual,
                         const SkillSlot& expected,
                         CUser* owner) {
    SIG_COMBO_SKILL actual_combo;
    SIG_COMBO_SKILL expected_combo;
    std::memset(&actual_combo, 0, sizeof(actual_combo));
    std::memset(&expected_combo, 0, sizeof(expected_combo));
    return actual.getComboSkillSaveData(&actual_combo) == owner &&
           expected.getComboSkillSaveData(&expected_combo) == owner &&
           std::memcmp(&actual_combo, &expected_combo,
                       sizeof(actual_combo)) == 0;
}

bool SameQuestState(const UserQuest& actual, const UserQuest& expected) {
    return actual.parent == expected.parent &&
           actual.clear_quest.save_flag == expected.clear_quest.save_flag &&
           std::memcmp(actual.clear_quest.clear_quest,
                       expected.clear_quest.clear_quest,
                       sizeof(actual.clear_quest.clear_quest)) == 0 &&
           std::memcmp(actual.play_quest, expected.play_quest,
                       sizeof(actual.play_quest)) == 0 &&
           std::memcmp(actual.play_quest_trigger,
                       expected.play_quest_trigger,
                       sizeof(actual.play_quest_trigger)) == 0 &&
           std::memcmp(&actual.authen_data, &expected.authen_data,
                       sizeof(actual.authen_data)) == 0 &&
           actual.urgent_quest_index == expected.urgent_quest_index &&
           std::memcmp(actual.quest_notify, expected.quest_notify,
                       sizeof(actual.quest_notify)) == 0;
}

bool BuildExpertJobInfoNotification(
    CUser* user,
    CCharacExpertJob* expert_job,
    const PreparedExpertJobExpChange& plan,
    PacketBuf& destination) {
    return expert_job && destination.clear() != 0 &&
           expert_job->BuildExpertJobInfoPacket(
               user, plan.expert_job_type, plan.final_expert_job_exp,
               static_cast<uint16_t>(expert_job->get_giveup_count()),
               plan.desired_recipe_flags, destination) &&
           IsPreparedExpertJobPacket(&destination);
}

bool BuildSkillInfoNotification(
    CUser* user,
    const SkillSlot& projected_skills,
    PacketBuf& destination) {
    return destination.clear() != 0 &&
           user->BuildSkillInfoPacket(projected_skills, destination) &&
           IsPreparedExpertJobPacket(&destination);
}

int AppendPreparedComboSkillTrees(PacketGuard& packet,
                                  const void* context) {
    const SkillSlot* const skill_slot =
        static_cast<const SkillSlot*>(context);
    return skill_slot ? skill_slot->getComboSkillSendInfo(packet) : 0;
}

bool BuildComboSkillNotification(
    CUser* user,
    const SkillSlot& projected_skills,
    int combo_skill_set,
    PacketBuf& destination) {
    if (destination.clear() == 0) return false;
    PacketGuard packet(&destination);
    return packet.get() &&
           skill_command_combo_protocol::BuildComboSkillInfoNotification(
               packet,
               combo_skill_set != 0,
               &AppendPreparedComboSkillTrees,
               &projected_skills) &&
           IsPreparedExpertJobPacket(packet.get());
}

bool BuildQuestInfoNotification(const UserQuest& quest,
                                PacketBuf& destination) {
    if (destination.clear() == 0) return false;
    PacketGuard packet(&destination);
    return packet.get() && quest.get_quest_info(
               reinterpret_cast<char*>(&packet)) &&
           IsPreparedExpertJobPacket(packet.get());
}

bool BuildBasicInfoNotification(
    CUser* user,
    const PreparedExpertJobExpChange& plan,
    PacketBuf& destination) {
    if (destination.clear() == 0) return false;
    PacketGuard packet(&destination);
    return packet.get() && packet.put_header(0, 2) == 1 &&
           packet.put_byte(0) == 1 && packet.put_short(1) == 1 &&
           user->make_basic_info_projected_expert_job(
               packet, 0, plan.expert_job_type,
               plan.final_expert_job_exp) != 0 &&
           packet.finalize(true) != 0 &&
           IsPreparedExpertJobPacket(packet.get());
}

bool SameExpertJobLiveState(
    CUser* user,
    const PreparedExpertJobExpChange& plan) {
    if (!plan.prepared || plan.owner != user || !user ||
        !user->getCurCharacR() ||
        user->get_acc_id() != plan.expected_account_id ||
        user->getCurCharacNo() != plan.expected_character_number ||
        user->get_unique_id() != plan.expected_unique_id ||
        user->get_state() != plan.expected_user_state ||
        user->get_charac_level() != plan.expected_character_level ||
        user->get_charac_job() != plan.expected_character_job ||
        user->GetCurCharacSkillTreeIndex() !=
            plan.expected_skill_tree_index ||
        user->GetCurCharacExpertJobType() != plan.expert_job_type ||
        user->GetCurCharacExpertJobExp() != plan.initial_expert_job_exp) {
        return false;
    }

    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    uint8_t live_recipe_flags[30];
    if (!expert_job) return false;
    if (expert_job->get_giveup_count() !=
            plan.expected_expert_job_giveup_count ||
        expert_job->get_disjoint_machine_endurance() !=
            plan.expected_disjoint_machine_endurance ||
        expert_job->get_disjoint_machine_grade() !=
            plan.expected_disjoint_machine_grade) {
        return false;
    }
    expert_job->CopyRecipeFlags(live_recipe_flags);
    if (std::memcmp(live_recipe_flags, plan.expected_recipe_flags,
                    sizeof(live_recipe_flags)) != 0) {
        return false;
    }
    if (!plan.level_up) return true;

    SkillSlot* const live_skills = user->getCurCharacSkillR();
    UserQuest* const live_quest = user->getCurCharacQuestR();
    return live_skills && live_quest && plan.expected_skill_slot &&
           plan.expected_quest &&
           SameSkillState(*live_skills, *plan.expected_skill_slot, user) &&
           SameQuestState(*live_quest, *plan.expected_quest) &&
           user->isComboSkillSet() == plan.expected_combo_skill_set;
}

bool SendPreparedExpertJobPacket(CUser* user, PacketBuf* packet) {
    if (!user || !IsPreparedExpertJobPacket(packet)) return false;
    PacketGuard prepared(packet);
    return user->Send(prepared) != 0;
}

bool BroadcastPreparedExpertJobPacket(CUser* user, PacketBuf* packet) {
    if (!user || !G_GameWorld() || !IsPreparedExpertJobPacket(packet)) {
        return false;
    }
    PacketGuard prepared(packet);
    return G_GameWorld()->send_all(prepared, user) != 0;
}

}  // namespace

PreparedExpertJobExpChange::PreparedExpertJobExpChange()
    : owner(0), expected_skill_slot(0), desired_skill_slot(0),
      expected_quest(0), expert_job_info_notification(0),
      skill_info_notification(0), combo_skill_notification(0),
      quest_info_notification(0), basic_info_notification(0),
      expected_account_id(0), expected_character_number(0),
      expected_unique_id(0), expected_user_state(0),
      expected_character_level(0), expected_character_job(0),
      expected_skill_tree_index(0), expert_job_type(0),
      initial_expert_job_exp(0), final_expert_job_exp(0),
      initial_expert_job_level(0), final_expert_job_level(0),
      expected_expert_job_giveup_count(0),
      expected_disjoint_machine_endurance(0),
      expected_disjoint_machine_grade(0),
      expected_combo_skill_set(0), desired_combo_skill_set(0),
      level_up(false), experience_changed(false), recipe_changed(false),
      expert_job_info_required(false), has_change(false), prepared(false),
      verified(false),
      committed(false), expert_job_info_published(false),
      notifications_published(false) {
    std::memset(expected_recipe_flags, 0, sizeof(expected_recipe_flags));
    std::memset(desired_recipe_flags, 0, sizeof(desired_recipe_flags));
}

PreparedExpertJobExpChange::~PreparedExpertJobExpChange() {
    Reset();
}

void PreparedExpertJobExpChange::Reset() {
    delete expected_skill_slot;
    delete desired_skill_slot;
    delete expected_quest;
    delete expert_job_info_notification;
    delete skill_info_notification;
    delete combo_skill_notification;
    delete quest_info_notification;
    delete basic_info_notification;
    expected_skill_slot = 0;
    desired_skill_slot = 0;
    expected_quest = 0;
    expert_job_info_notification = 0;
    skill_info_notification = 0;
    combo_skill_notification = 0;
    quest_info_notification = 0;
    basic_info_notification = 0;
    owner = 0;
    expected_account_id = 0;
    expected_character_number = 0;
    expected_unique_id = 0;
    expected_user_state = 0;
    expected_character_level = 0;
    expected_character_job = 0;
    expected_skill_tree_index = 0;
    expert_job_type = 0;
    initial_expert_job_exp = 0;
    final_expert_job_exp = 0;
    initial_expert_job_level = 0;
    final_expert_job_level = 0;
    expected_expert_job_giveup_count = 0;
    expected_disjoint_machine_endurance = 0;
    expected_disjoint_machine_grade = 0;
    expected_combo_skill_set = 0;
    desired_combo_skill_set = 0;
    std::memset(expected_recipe_flags, 0, sizeof(expected_recipe_flags));
    std::memset(desired_recipe_flags, 0, sizeof(desired_recipe_flags));
    level_up = false;
    experience_changed = false;
    recipe_changed = false;
    expert_job_info_required = false;
    has_change = false;
    prepared = false;
    verified = false;
    committed = false;
    expert_job_info_published = false;
    notifications_published = false;
}

bool PrepareExpertJobExpChange(
    CUser* user,
    int requested_expert_job_exp,
    PreparedExpertJobExpChange& plan) {
    return PrepareExpertJobExpChange(
        user, requested_expert_job_exp, false, plan);
}

bool PrepareExpertJobExpChange(
    CUser* user,
    int requested_expert_job_exp,
    bool require_expert_job_info,
    PreparedExpertJobExpChange& plan) {
    plan.Reset();
    if (!user || !user->getCurCharacR() || !G_CDataManager()) {
        return false;
    }

    int final_expert_job_exp = 0;
    bool level_up = false;
    if (!CExpertJob::PlanExpertJobExp(user, requested_expert_job_exp,
                                      final_expert_job_exp, level_up)) {
        return false;
    }
    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    STExpertJobScript* const script = G_CDataManager()->GetExpertJobScript(
        user->GetCurCharacExpertJobType());
    if (!expert_job || !script) return false;

    plan.owner = user;
    plan.expected_account_id = user->get_acc_id();
    plan.expected_character_number = user->getCurCharacNo();
    plan.expected_unique_id = user->get_unique_id();
    plan.expected_user_state = user->get_state();
    plan.expected_character_level = user->get_charac_level();
    plan.expected_character_job = user->get_charac_job();
    plan.expected_skill_tree_index = user->GetCurCharacSkillTreeIndex();
    plan.expert_job_type = user->GetCurCharacExpertJobType();
    plan.initial_expert_job_exp = user->GetCurCharacExpertJobExp();
    plan.final_expert_job_exp = final_expert_job_exp;
    plan.initial_expert_job_level = user->GetCurExpertJobLevel(
        plan.initial_expert_job_exp);
    plan.final_expert_job_level = user->GetCurExpertJobLevel(
        plan.final_expert_job_exp);
    plan.expected_expert_job_giveup_count = expert_job->get_giveup_count();
    plan.expected_disjoint_machine_endurance =
        expert_job->get_disjoint_machine_endurance();
    plan.expected_disjoint_machine_grade =
        expert_job->get_disjoint_machine_grade();
    plan.level_up = level_up;
    plan.expected_combo_skill_set = user->isComboSkillSet();
    plan.desired_combo_skill_set = plan.expected_combo_skill_set;
    expert_job->CopyRecipeFlags(plan.expected_recipe_flags);
    if (!expert_job->PlanAutoLearnRecipes(
            script, plan.final_expert_job_exp,
            plan.desired_recipe_flags)) {
        plan.Reset();
        return false;
    }
    plan.experience_changed = plan.level_up ||
        plan.initial_expert_job_exp != plan.final_expert_job_exp;
    if (!require_expert_job_info && !plan.experience_changed) {
        // Preserve the ordinary IncreaseExpertJobExp no-op contract.  Command
        // owners that always owe NOTI205 pass require_expert_job_info=true and
        // retain any pending auto-learn recipe delta.
        std::memcpy(plan.desired_recipe_flags, plan.expected_recipe_flags,
                    sizeof(plan.desired_recipe_flags));
    }
    plan.recipe_changed = std::memcmp(
        plan.expected_recipe_flags, plan.desired_recipe_flags,
        sizeof(plan.expected_recipe_flags)) != 0;
    plan.expert_job_info_required = require_expert_job_info ||
        plan.experience_changed || plan.recipe_changed;
    plan.has_change = plan.experience_changed || plan.recipe_changed;
    if (!plan.has_change && !plan.expert_job_info_required) {
        plan.prepared = true;
        return true;
    }

    try {
        if (plan.level_up) {
            SkillSlot* const live_skills = user->getCurCharacSkillR();
            UserQuest* const live_quest = user->getCurCharacQuestR();
            if (!live_skills || !live_quest || !G_GameWorld()) {
                plan.Reset();
                return false;
            }
            plan.expected_skill_slot = new SkillSlot(*live_skills);
            plan.desired_skill_slot = new SkillSlot(*live_skills);
            plan.expected_quest = new UserQuest(*live_quest);
            if (!plan.expected_skill_slot || !plan.desired_skill_slot ||
                !plan.expected_quest) {
                plan.Reset();
                return false;
            }
            for (unsigned int index = 0;
                 index < script->unknown_exp_pairs.size(); ++index) {
                const int skill_index = script->unknown_exp_pairs[index].first;
                if (skill_index <= 0 ||
                    plan.desired_skill_slot->project_growtype_skill(
                        plan.expected_character_job, skill_index,
                        plan.final_expert_job_level,
                        static_cast<ENUM_SKILL_TREE_KIND>(0)) < 0 ||
                    plan.desired_skill_slot->project_growtype_skill(
                        plan.expected_character_job, skill_index,
                        plan.final_expert_job_level,
                        static_cast<ENUM_SKILL_TREE_KIND>(1)) < 0) {
                    plan.Reset();
                    return false;
                }
            }
            if (plan.expected_character_job ==
                oldsrv::config::kCharacterJobDemonicSwordman) {
                plan.desired_skill_slot->eraseDuplicationComboSKill();
                if (!SameComboSkillState(*plan.expected_skill_slot,
                                         *plan.desired_skill_slot, user)) {
                    // The fixed-buffer commit cannot allocate a replacement
                    // combo tree.  Normal expert growth does not alter combo
                    // state; reject a corrupt duplicate reference up front.
                    plan.Reset();
                    return false;
                }
                plan.desired_combo_skill_set = 0;
            }
        }
    } catch (...) {
        plan.Reset();
        return false;
    }

    if (plan.expert_job_info_required) {
        if (!AllocateExpertJobPacket(plan.expert_job_info_notification) ||
            !BuildExpertJobInfoNotification(
                user, expert_job, plan,
                *plan.expert_job_info_notification)) {
            plan.Reset();
            return false;
        }
    }
    if (plan.experience_changed) {
        if (!AllocateExpertJobPacket(plan.basic_info_notification) ||
            !BuildBasicInfoNotification(
                user, plan, *plan.basic_info_notification)) {
            plan.Reset();
            return false;
        }
    }
    if (plan.level_up) {
        if (!AllocateExpertJobPacket(plan.skill_info_notification) ||
            !BuildSkillInfoNotification(
                user, *plan.desired_skill_slot,
                *plan.skill_info_notification) ||
            !AllocateExpertJobPacket(plan.quest_info_notification) ||
            !BuildQuestInfoNotification(
                *plan.expected_quest, *plan.quest_info_notification)) {
            plan.Reset();
            return false;
        }
        if (plan.expected_character_job ==
            oldsrv::config::kCharacterJobDemonicSwordman) {
            if (!AllocateExpertJobPacket(plan.combo_skill_notification) ||
                !BuildComboSkillNotification(
                    user, *plan.desired_skill_slot,
                    plan.expected_combo_skill_set,
                    *plan.combo_skill_notification)) {
                plan.Reset();
                return false;
            }
        }
    }
    plan.prepared = true;
    return true;
}

bool VerifyExpertJobExpChange(
    CUser* user,
    PreparedExpertJobExpChange& plan) {
    plan.verified = false;
    if (!SameExpertJobLiveState(user, plan)) return false;
    if (!plan.has_change && !plan.expert_job_info_required) {
        plan.verified = true;
        return true;
    }

    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) return false;
    bool valid = false;
    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    valid = true;
    if (plan.expert_job_info_required) {
        valid = BuildExpertJobInfoNotification(
                    user, expert_job, plan, *candidate) &&
                SamePreparedPacket(candidate,
                                   plan.expert_job_info_notification);
    }
    if (valid && plan.experience_changed) {
        valid = BuildBasicInfoNotification(user, plan, *candidate) &&
                SamePreparedPacket(candidate, plan.basic_info_notification);
    }
    if (valid && plan.level_up) {
        valid = BuildSkillInfoNotification(
                    user, *plan.desired_skill_slot, *candidate) &&
                SamePreparedPacket(candidate, plan.skill_info_notification) &&
                BuildQuestInfoNotification(
                    *user->getCurCharacQuestR(), *candidate) &&
                SamePreparedPacket(candidate, plan.quest_info_notification);
        if (valid && plan.combo_skill_notification) {
            valid = BuildComboSkillNotification(
                        user, *plan.desired_skill_slot,
                        plan.expected_combo_skill_set, *candidate) &&
                    SamePreparedPacket(candidate,
                                       plan.combo_skill_notification);
        }
    }
    delete candidate;
    plan.verified = valid;
    return valid;
}

bool CommitExpertJobExpChange(
    CUser* user,
    PreparedExpertJobExpChange& plan) {
    if (!CanCommitExpertJobExpChange(user, plan)) {
        return false;
    }
    if (!plan.has_change) {
        plan.committed = true;
        return true;
    }

    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    SkillSlot* const live_skills = plan.level_up
        ? user->getCurCharacSkillW() : 0;
    // Every failure-capable projection/allocation was completed by Prepare and
    // Verify.  From this point onward the writes are scalar or fixed-buffer
    // replacements; their return values carry no failure state.
    if (plan.experience_changed) {
        user->SetCurCharacExpertJobExp(plan.final_expert_job_exp);
    }
    if (plan.recipe_changed) {
        static_cast<void>(expert_job->CommitRecipeFlags(
            plan.desired_recipe_flags));
    }
    if (plan.level_up) {
        live_skills->set_skill_slot_at_index(
            const_cast<char*>(reinterpret_cast<const char*>(
                plan.desired_skill_slot->get_skillslot_buf(
                    static_cast<ENUM_SKILL_TREE_KIND>(0)))),
            sizeof(_Mastered_skill) * 204,
            static_cast<ENUM_SKILL_TREE_KIND>(0));
        live_skills->set_skill_slot_at_index(
            const_cast<char*>(reinterpret_cast<const char*>(
                plan.desired_skill_slot->get_skillslot_buf(
                    static_cast<ENUM_SKILL_TREE_KIND>(1)))),
            sizeof(_Mastered_skill) * 204,
            static_cast<ENUM_SKILL_TREE_KIND>(1));
        live_skills->set_remain_sp(
            plan.desired_skill_slot->get_remain_sp_at_index(
                static_cast<ENUM_SKILL_TREE_KIND>(0)),
            plan.desired_skill_slot->get_remain_sp_at_index(
                static_cast<ENUM_SKILL_TREE_KIND>(1)),
            plan.desired_skill_slot->get_remain_sfp_at_index(
                ENUM_SKILL_TREE_SFP_0),
            plan.desired_skill_slot->get_remain_sfp_at_index(
                ENUM_SKILL_TREE_SFP_1));
        user->setComboSkillSet(plan.desired_combo_skill_set != 0);
    }
    plan.committed = true;
    return true;
}

bool CanCommitExpertJobExpChange(
    CUser* user,
    const PreparedExpertJobExpChange& plan) {
    return plan.prepared && plan.verified && !plan.committed &&
           SameExpertJobLiveState(user, plan);
}

bool PublishPreparedExpertJobInfo(
    CUser* user,
    PreparedExpertJobExpChange& plan) {
    if (!plan.committed || plan.owner != user ||
        plan.expert_job_info_published) {
        return false;
    }
    if (!plan.expert_job_info_required) {
        plan.expert_job_info_published = true;
        return true;
    }
    if (!SendPreparedExpertJobPacket(
            user, plan.expert_job_info_notification)) {
        return false;
    }
    plan.expert_job_info_published = true;
    return true;
}

bool PublishPreparedExpertJobNotifications(
    CUser* user,
    PreparedExpertJobExpChange& plan) {
    if (!plan.committed || !plan.expert_job_info_published ||
        plan.owner != user || plan.notifications_published) {
        return false;
    }
    if (!plan.experience_changed) {
        plan.notifications_published = true;
        return true;
    }
    if (plan.level_up) {
        if (!SendPreparedExpertJobPacket(user, plan.skill_info_notification) ||
            (plan.combo_skill_notification &&
             !SendPreparedExpertJobPacket(
                 user, plan.combo_skill_notification)) ||
            !SendPreparedExpertJobPacket(user, plan.quest_info_notification) ||
            !BroadcastPreparedExpertJobPacket(
                user, plan.basic_info_notification)) {
            return false;
        }
        user->LogHistory("ExpertJobLv+,%d,%d,%d",
                         plan.expected_character_level,
                         plan.expert_job_type,
                         plan.final_expert_job_level);
    } else if (!SendPreparedExpertJobPacket(
                   user, plan.basic_info_notification)) {
        return false;
    }
    plan.notifications_published = true;
    return true;
}

bool PublishExpertJobExpChange(
    CUser* user,
    PreparedExpertJobExpChange& plan) {
    return PublishPreparedExpertJobInfo(user, plan) &&
           PublishPreparedExpertJobNotifications(user, plan);
}

bool CExpertJob::CanPublishExpertJobExpChange(
    CUser* user,
    int committed_expert_job_exp,
    bool level_up) {
    PreparedExpertJobExpChange plan;
    return PrepareExpertJobExpChange(user, committed_expert_job_exp, plan) &&
           plan.level_up == level_up &&
           VerifyExpertJobExpChange(user, plan);
}

void CExpertJob::PublishExpertJobExpChange(CUser* user,
                                           int previous_expert_job_exp,
                                           int committed_expert_job_exp,
                                           bool level_up) {
    // Retained as a source-compatible symbol for out-of-tree legacy modules.
    // Failure-atomic in-tree owners use PreparedExpertJobExpChange before they
    // commit.  A post-commit call cannot reconstruct the old exact snapshot.
    (void)user;
    (void)previous_expert_job_exp;
    (void)committed_expert_job_exp;
    (void)level_up;
}

// IDA_EA: 0x849AE40
// IDA_NAME: _ZN10expert_job10CExpertJob20IncreaseExpertJobExpEP5CUseri
// DEMANGLED: expert_job::CExpertJob::IncreaseExpertJobExp(CUser *,int)
void CExpertJob::IncreaseExpertJobExp(CUser* user, int expert_job_exp) {
    PreparedExpertJobExpChange plan;
    if (!PrepareExpertJobExpChange(user, expert_job_exp, plan) ||
        !VerifyExpertJobExpChange(user, plan) ||
        !CommitExpertJobExpChange(user, plan)) {
        return;
    }
    static_cast<void>(expert_job::PublishExpertJobExpChange(user, plan));
}

// IDA_EA: 0x8234796
// IDA_NAME: _ZN10expert_job10CExpertJob7GetTypeEv
// DEMANGLED: expert_job::CExpertJob::GetType(void)
int CExpertJob::GetType() {
    return type_;
}

// IDA_EA: 0x849B2E8
// IDA_NAME: _ZN10expert_job10CExpertJob14GetSuccessRateEP5CUserPK14CStackableItemRi
// DEMANGLED: expert_job::CExpertJob::GetSuccessRate(CUser *,CStackableItem const*,int &)
stCompoundRate* CExpertJob::GetSuccessRate(
    CUser* user,
    const CStackableItem* recipe,
    int& rate_variation) {
    rate_variation = 0;
    STExpertJobScript* const script =
        G_CDataManager()->GetExpertJobScript(
            user->GetCurCharacExpertJobType());
    if (!script) {
        return 0;
    }

    const std::map<int, int>::const_iterator required_level =
        script->int_map_230.find(recipe->get_index());
    if (required_level == script->int_map_230.end()) {
        return 0;
    }

    const int level_difference =
        required_level->second -
        user->GetCurExpertJobLevel(
            user->GetCurCharacExpertJobExp());
    stCompoundRate* const compound_rate =
        script->GetCompoundRate(level_difference);
    if (!compound_rate) {
        return 0;
    }

    rate_variation = static_cast<int>(
        user->getCurCharacInvenR()
            ->GetExpertJobCompoundRateVariation(
                static_cast<ENUM_EXPERT_JOB_TYPE>(
                    user->GetCurCharacExpertJobType()),
                user->GetCurExpertJobLevel(
                    user->GetCurCharacExpertJobExp())));
    return compound_rate;
}

// IDA_EA: 0x849B462
// IDA_NAME: _ZN10expert_job10CExpertJob9IsSuccessEP5CUserPK14CStackableItemRi
// DEMANGLED: expert_job::CExpertJob::IsSuccess(CUser *,CStackableItem const*,int &)
bool CExpertJob::IsSuccess(CUser* user,
                           const CStackableItem* recipe,
                           int& expert_job_exp) {
    int rate_variation = 0;
    stCompoundRate* const success_rate =
        GetSuccessRate(user, recipe, rate_variation);
    if (!success_rate) {
        return false;
    }

    const int64_t success_threshold =
        static_cast<int64_t>(success_rate->rates[0]) + rate_variation;
    const unsigned int success_roll = get_rand_int(100);
    if (success_threshold <=
        static_cast<int64_t>(success_roll % 100u)) {
        return false;
    }

    const int minimum_exp = success_rate->rates[1];
    const int maximum_exp = success_rate->rates[2];
    const int64_t experience_outcome_count =
        static_cast<int64_t>(maximum_exp) - minimum_exp + 1;
    if (minimum_exp < 0 || maximum_exp < minimum_exp ||
        experience_outcome_count <= 0 ||
        experience_outcome_count > INT_MAX) {
        return false;
    }
    const int experience_range =
        static_cast<int>(experience_outcome_count);
    const unsigned int experience_roll = get_rand_int(experience_range);
    expert_job_exp = minimum_exp + static_cast<int>(
        experience_roll % static_cast<unsigned int>(experience_range));

    STItemScript::SEXPERTJOB::stExpertJobAdditionalExp additional_exp;
    const int expert_job_level =
        user->GetCurExpertJobLevel(
            user->GetCurCharacExpertJobExp());
    user->getCurCharacInvenR()->GetExpertJobAddtionalExp(
        static_cast<ENUM_EXPERT_JOB_TYPE>(
            user->GetCurCharacExpertJobType()),
        expert_job_level,
        additional_exp);
    const unsigned int additional_exp_roll = get_rand_int(100);
    if (additional_exp.value_00 > static_cast<float>(
            additional_exp_roll % 100u)) {
        const int64_t final_expert_job_exp =
            static_cast<int64_t>(expert_job_exp) + additional_exp.value_04;
        if (final_expert_job_exp < INT_MIN ||
            final_expert_job_exp > INT_MAX) {
            return false;
        }
        expert_job_exp = static_cast<int>(final_expert_job_exp);
    }
    return true;
}

// IDA_EA: 0x849B590
// IDA_NAME: _ZN10expert_job10CExpertJob13IsLearnRecipeEP5CUserPK14CStackableItem
// DEMANGLED: expert_job::CExpertJob::IsLearnRecipe(CUser *,CStackableItem const*)
bool CExpertJob::IsLearnRecipe(
    CUser* user,
    const CStackableItem* recipe) {
    if (!user || !recipe) {
        return false;
    }
    STExpertJobScript* const script =
        G_CDataManager()->GetExpertJobScript(
            user->GetCurCharacExpertJobType());
    if (!script) {
        cMyTrace trace(
            "static bool expert_job::CExpertJob::IsLearnRecipe(CUser*, const CStackableItem*)",
            319,
            0);
        trace("EXPERT_JOB_ERROR : GetExpertJobScript() charac_no(%d)",
              user->getCurCharacNo());
        return false;
    }

    const int recipe_index =
        script->GetRecipeInfoIndex(recipe->get_index());
    if (recipe_index < 0) {
        cMyTrace trace(
            "static bool expert_job::CExpertJob::IsLearnRecipe(CUser*, const CStackableItem*)",
            326,
            0);
        trace("EXPERT_JOB_ERROR : GetRecipeInfoIndex() charac_no(%d)",
              user->getCurCharacNo());
        return false;
    }

    CCharacExpertJob* const expert_job =
        static_cast<CCharacExpertJob*>(
            user->GetCharacExpandData(
                static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!expert_job) {
        return false;
    }
    if (expert_job->get_recipe(recipe_index) == 1) {
        return true;
    }
    if (GlobalData::s_pGMAccounts_ && GlobalData::s_pGMAccounts_->isGM(
            static_cast<uint32_t>(user->get_acc_id()))) {
        return true;
    }

    cMyTrace trace(
        "static bool expert_job::CExpertJob::IsLearnRecipe(CUser*, const CStackableItem*)",
        334,
        0);
    trace("EXPERT_JOB_ERROR : get_recipe() charac_no(%d)",
          user->getCurCharacNo());
    return false;
}

// IDA_EA: 0x849C7B6
// IDA_NAME: _ZN10expert_job10CEnchanter14OnStartMissionEP5CUserS2_
// DEMANGLED: expert_job::CEnchanter::OnStartMission(CUser *,CUser *)
int CEnchanter::OnStartMission(CUser* user, CUser* peer_user) {
    mission_user_ = user;
    mission_unique_id_ = static_cast<unsigned short>(user->get_unique_id());
    user->SetCurCharacExpertJob(this);

    peer_user_ = peer_user;
    peer_unique_id_ =
        static_cast<unsigned short>(peer_user->get_unique_id());
    return peer_user->SetCurCharacExpertJob(this);
}

// IDA_EA: 0x849DF5E
// IDA_NAME: _ZN10expert_job10CEnchanter19OnPutItemForEnchantEP5CUserP18MSG_STATIC_COMMAND
// DEMANGLED: expert_job::CEnchanter::OnPutItemForEnchant(
//             CUser *,MSG_STATIC_COMMAND *)
char CEnchanter::OnPutItemForEnchant(CUser* user,
                                     MSG_STATIC_COMMAND* command) {
    MSG_PUT_ITEM_FOR_ENCHANT* const request =
        reinterpret_cast<MSG_PUT_ITEM_FOR_ENCHANT*>(command);
    const int result = _PutItemForEnchant(
        user,
        static_cast<int>(request->action_type),
        &request->item.position,
        request->item.item_id());
    if (result) {
        return static_cast<char>(user->SendCmdErrorPacket(
            ENUM_CMDPACKET_PUT_ITEM_FOR_ENCHANT,
            static_cast<unsigned char>(result)));
    }
    return 0;
}

// IDA_EA: 0x849DFCC
// IDA_NAME: _ZN10expert_job10CEnchanter12OnTryEnchantEP5CUserP18MSG_STATIC_COMMAND
// DEMANGLED: expert_job::CEnchanter::OnTryEnchant(
//             CUser *,MSG_STATIC_COMMAND *)
void CEnchanter::OnTryEnchant(CUser* user,
                              MSG_STATIC_COMMAND* command) {
    MSG_TRY_ENCHANT* const request =
        reinterpret_cast<MSG_TRY_ENCHANT*>(command);
    const int item_id = static_cast<int>(request->recipe_item_id);
    recipe_item_ = static_cast<CStackableItem*>(
        G_CDataManager()->find_item(item_id));

    const int result = _TryEnchant(
        user,
        &request->item_position,
        static_cast<ENUM_TRY_ENCHANT_TYPE>(request->action_type));
    if (result) {
        static_cast<void>(user->SendCmdErrorPacket(
            ENUM_CMDPACKET_TRY_ENCHANT,
            static_cast<unsigned char>(result)));
        return;
    }

    APSystem::CUserProc::ClearActionAndSendtoUser(
        user,
        static_cast<APSystem::_ActionGroupIndex>(31),
        0,
        static_cast<ENUM_PACKETCLASS>(0));
}

// IDA_EA: 0x849E07E
// IDA_NAME: _ZN10expert_job10CEnchanter14OnAgreeEnchantEP5CUserP18MSG_STATIC_COMMAND
// DEMANGLED: expert_job::CEnchanter::OnAgreeEnchant(
//             CUser *,MSG_STATIC_COMMAND *)
char CEnchanter::OnAgreeEnchant(CUser* user,
                                MSG_STATIC_COMMAND* command) {
    const int result = _AgreeEnchant(
        user, static_cast<ENUM_AGREE_ENCHANT_TYPE>(command->action_type));
    if (!result) {
        return 0;
    }

    static_cast<void>(user->SendCmdErrorPacket(
        ENUM_CMDPACKET_AGREE_ENCHANT,
        static_cast<unsigned char>(result)));
    if (!mission_user_) {
        return 0;
    }
    return static_cast<char>(mission_user_->SendCmdErrorPacket(
        ENUM_CMDPACKET_AGREE_ENCHANT,
        static_cast<unsigned char>(result)));
}

// IDA_EA: 0x849E214
// IDA_NAME: _ZN10expert_job13CExpertJobMgr11OnLeaveUserEP5CUser
// DEMANGLED: expert_job::CExpertJobMgr::OnLeaveUser(CUser *)
char CExpertJobMgr::OnLeaveUser(CUser* user) {
    CExpertJob* const expert_job = user->GetCurCharacExpertJob();
    const char has_expert_job = static_cast<char>(expert_job != 0);
    if (!has_expert_job) {
        return has_expert_job;
    }

    expert_job->OnCloseMission(
        user, static_cast<ENUM_CLOSE_MISSION_TYPE>(1));
    return has_expert_job;
}

}  // namespace expert_job

// IDA_EA: 0x868BA58
// IDA_NAME: _ZN5CUser27CalculateExpertJobMaterialsERSt6vectorISt4pairIiiESaIS2_EE
// DEMANGLED: CUser::CalculateExpertJobMaterials(std::vector<std::pair<int,int> >&)
void CUser::CalculateExpertJobMaterials(
    std::vector<std::pair<int, int> >& materials) {
    const int expert_job_level =
        GetCurExpertJobLevel(GetCurCharacExpertJobExp());
    const ENUM_EXPERT_JOB_TYPE expert_job_type =
        static_cast<ENUM_EXPERT_JOB_TYPE>(
            GetCurCharacExpertJobType());
    const CInventory* const inventory = getCurCharacInvenR();
    const float variation =
        inventory->GetExpertJobCompoundMaterialVariation(
            expert_job_type, expert_job_level) /
        100.0f;

    std::vector<std::pair<int, int> > additions(materials);
    std::vector<std::pair<int, int> >::iterator addition =
        additions.begin();
    std::vector<std::pair<int, int> >::iterator material =
        materials.begin();
    while (addition != additions.end() &&
           material != materials.end()) {
        addition->second =
            static_cast<int>(addition->second * variation);
        material->second += addition->second;
        if (material->second == 0) {
            material->second = 1;
        }
        ++addition;
        ++material;
    }
}
