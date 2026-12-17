#include "old_game/progression/career/character_expert_job.h"

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/quest/expert_job_payload.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/stream_expert_job.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <cstring>
#include <limits.h>
#include <vector>


namespace {


bool ResolveOrdinaryRecipe(STExpertJobScript* script,
                           unsigned long item_index,
                           int& recipe_index,
                           stRecipeInfo*& recipe) {
    if (!script || item_index == 0UL || item_index > static_cast<unsigned long>(INT_MAX)) {
        return false;
    }
    recipe_index = script->GetRecipeInfoIndex(item_index);
    if (recipe_index < 0 || recipe_index >= 240) return false;
    recipe = script->GetRecipeInfo(recipe_index);
    const std::map<int, int>::const_iterator level =
        script->int_map_230.find(static_cast<int>(item_index));
    return recipe && recipe->recipe_item_index == item_index &&
        recipe->result_item_index != 0u && recipe->required_level > 0u &&
        recipe->required_level <= 255u && level != script->int_map_230.end() &&
        level->second == static_cast<int>(recipe->required_level);
}


bool ProjectAutoLearnRecipes(STExpertJobScript* script,
                            int projected_level,
                            uint8_t flags[30]) {
    const STExpertJobScript::stSupplementalData& supplemental =
        static_cast<const STExpertJobScript&>(*script).GetSupplementalData();
    for (std::map<int, int>::const_iterator entry =
             supplemental.auto_learn_recipes.begin();
         entry != supplemental.auto_learn_recipes.end(); ++entry) {
        if (entry->first <= 0 || entry->first > 255 || entry->second <= 0) {
            return false;
        }
        if (entry->first > projected_level) continue;
        const int ordinary_index = script->GetRecipeInfoIndex(
            static_cast<unsigned long>(entry->second));
        int rarity_matches = 0;
        for (std::map<int, STExpertJobScript::stRarityRecipeInfo>::const_iterator
                 rarity = supplemental.rarity_recipes.begin();
             rarity != supplemental.rarity_recipes.end(); ++rarity) {
            if (rarity->second.recipe_item_index != entry->second) continue;
            if (rarity->first < 0 || rarity->first > 255 ||
                rarity->second.required_level != entry->first) return false;
            ++rarity_matches;
        }
        if (ordinary_index >= 0) {
            int resolved_index = -1;
            stRecipeInfo* recipe = 0;
            if (rarity_matches != 0 ||
                !ResolveOrdinaryRecipe(script,
                    static_cast<unsigned long>(entry->second),
                    resolved_index, recipe) ||
                recipe->required_level != static_cast<unsigned int>(entry->first)) {
                return false;
            }
            flags[resolved_index / 8] |=
                static_cast<uint8_t>(1u << (resolved_index % 8));
        } else {
            // Enchanter card-quality recipes are qualifications, not indices
            // in the 240-bit ordinary recipe book. NOTI205 serializes them
            // separately from rarity_recipes, using their declared levels.
            if (rarity_matches != 1 || !G_CDataManager() ||
                G_CDataManager()->GetExpertJobScript(1) != script) return false;
        }
    }
    return true;
}


}  // namespace


namespace expert_job {

typedef char CCharacExpertJob_Size_Must_Be_0x30[
    (sizeof(CCharacExpertJob) == 0x30) ? 1 : -1];

// IDA_EA: 0x832AF52
// IDA_NAME: _ZN10expert_job16CCharacExpertJobC2Ev
// DEMANGLED: expert_job::CCharacExpertJob::CCharacExpertJob(void)
CCharacExpertJob::CCharacExpertJob()
    : charac_expand::CData() {}

// IDA_EA: 0x832B064
// IDA_NAME: _ZN10expert_job16CCharacExpertJob6_resetEv
// DEMANGLED: expert_job::CCharacExpertJob::_reset(void)
int CCharacExpertJob::_reset() {
    giveup_count_ = 0;
    disjoint_machine_endurance_ = 0;
    disjoint_machine_grade_ = 0;
    for (int index = 0; index <= 29; ++index) {
        recipe_flags_[index] = 0;
    }
    return 0;
}


// IDA_EA: 0x832B0AC
// IDA_NAME: _ZN10expert_job16CCharacExpertJob9_saveDataEP5CUser
// DEMANGLED: expert_job::CCharacExpertJob::_saveData(CUser *)
int CCharacExpertJob::_saveData(CUser* user) {
    Stream* stream =
        GlobalData::s_stream_pool->Acquire("CharacExpertJob.cpp", 22);
    CStreamGuard guard(stream, true);
    *guard << 0x181;
    *guard << user->GetUID();

    SIG_EXPERT_JOB* payload = guard->GetInBuffer<SIG_EXPERT_JOB>();
    std::memset(payload, 0, sizeof(*payload));
    payload->charac_no = user->getCurCharacNo();
    payload->expert_job_giveup_cnt = giveup_count_;
    payload->expert_job_info = disjoint_machine_endurance_;
    payload->expert_job_info_ex = disjoint_machine_grade_;
    std::memcpy(payload->recipe, recipe_flags_, sizeof(recipe_flags_));
    GlobalData::s_msgq_mgr->put(MsgQueueMgr::DB_Q, guard);
    return 1;
}


// IDA_EA: 0x832B1FE
// IDA_NAME: _ZN10expert_job16CCharacExpertJob8loadDataEP5CUserPc
// DEMANGLED: expert_job::CCharacExpertJob::loadData(CUser *,char *)
bool CCharacExpertJob::loadData(CUser* user, char* data) {
    (void)user;
    const SIG_EXPERT_JOB* payload =
        reinterpret_cast<const SIG_EXPERT_JOB*>(data);
    giveup_count_ = payload->expert_job_giveup_cnt;
    disjoint_machine_endurance_ = payload->expert_job_info;
    disjoint_machine_grade_ = payload->expert_job_info_ex;
    for (int index = 0; index <= 29; ++index) {
        recipe_flags_[index] = payload->recipe[index];
    }
    return true;
}


// IDA_EA: 0x832B264
// IDA_NAME: _ZN10expert_job16CCharacExpertJob10set_recipeEi
// DEMANGLED: expert_job::CCharacExpertJob::set_recipe(int)
int CCharacExpertJob::set_recipe(int recipe_index) {
    if (recipe_index < 0 || recipe_index >= 240) {
        return 0;
    }
    const int byte_index = recipe_index / 8;
    const int bit_index = recipe_index % 8;
    if (byte_index < 0 || byte_index > 29) {
        return 0;
    }
    if (((recipe_flags_[byte_index] >> bit_index) & 1) != 0) {
        return 0;
    }
    recipe_flags_[byte_index] |= static_cast<uint8_t>(1 << bit_index);
    return 1;
}


// IDA_EA: 0x832B306
// IDA_NAME: _ZNK10expert_job16CCharacExpertJob10get_recipeEi
// DEMANGLED: expert_job::CCharacExpertJob::get_recipe(int)const
int CCharacExpertJob::get_recipe(int recipe_index) const {
    if (recipe_index < 0 || recipe_index >= 240) {
        return 0;
    }
    const int byte_index = recipe_index / 8;
    if (byte_index >= 0 && byte_index <= 29) {
        return (recipe_flags_[byte_index] >> (recipe_index % 8)) & 1;
    }
    return 0;
}


// IDA_EA: 0x832B36C
// IDA_NAME: _ZN10expert_job16CCharacExpertJob10InitScriptEP17STExpertJobScript
// DEMANGLED: expert_job::CCharacExpertJob::InitScript(STExpertJobScript *)
int CCharacExpertJob::InitScript(STExpertJobScript* script) {
    disjoint_machine_endurance_ = script->dword_274;
    disjoint_machine_grade_ = 0;
    for (int index = 0; index <= 29; ++index) {
        recipe_flags_[index] = 0;
    }
    alter();
    return 1;
}


// IDA_EA: 0x832B3C0
// IDA_NAME: _ZN10expert_job16CCharacExpertJob11learnRecipeEmP17STExpertJobScripti
// DEMANGLED: expert_job::CCharacExpertJob::learnRecipe(unsigned long,STExpertJobScript *,int)
int CCharacExpertJob::learnRecipe(unsigned long recipe_result_item_index,
                                  STExpertJobScript* script,
                                  int expert_job_level) {
    int recipe_index = -1;
    stRecipeInfo* recipe_info = 0;
    if (expert_job_level <= 0 || expert_job_level > 255 ||
        !ResolveOrdinaryRecipe(script, recipe_result_item_index,
                               recipe_index, recipe_info) ||
        recipe_info->required_level > static_cast<unsigned int>(expert_job_level + 2) ||
        set_recipe(recipe_index) != 1) {
        return 0;
    }
    alter();
    return 1;
}


void CCharacExpertJob::CopyRecipeFlags(uint8_t destination[30]) const {
    if (destination) {
        std::memcpy(destination, recipe_flags_, sizeof(recipe_flags_));
    }
}


bool CCharacExpertJob::CommitRecipeFlags(const uint8_t recipe_flags[30]) {
    if (!recipe_flags) {
        return false;
    }
    if (std::memcmp(recipe_flags_, recipe_flags, sizeof(recipe_flags_)) != 0) {
        std::memcpy(recipe_flags_, recipe_flags, sizeof(recipe_flags_));
        alter();
    }
    return true;
}


bool CCharacExpertJob::PlanAutoLearnRecipes(
    STExpertJobScript* script,
    int projected_expert_exp,
    uint8_t projected_recipe_flags[30]) const {
    if (!script || !projected_recipe_flags || projected_expert_exp < 0) {
        return false;
    }
    CopyRecipeFlags(projected_recipe_flags);
    const int projected_level = static_cast<int>(
        script->GetLevel(static_cast<uint32_t>(projected_expert_exp)));
    if (projected_level <= 0) {
        return false;
    }
    return ProjectAutoLearnRecipes(script, projected_level, projected_recipe_flags);
}


bool CCharacExpertJob::PlanLearnRecipe(
    CUser* user,
    unsigned long recipe_item_index,
    uint8_t expected_recipe_flags[30],
    uint8_t desired_recipe_flags[30],
    PacketBuf& notification) const {
    if (!user || !expected_recipe_flags || !desired_recipe_flags ||
        !G_CDataManager() || user->GetCharacExpandData(
            static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)) != this) return false;
    const int job_type = user->GetCurCharacExpertJobType();
    if (job_type != 1 && job_type != 2 && job_type != 4) return false;
    STExpertJobScript* const script = G_CDataManager()->GetExpertJobScript(job_type);
    const int experience = user->GetCurCharacExpertJobExp();
    if (!script || experience < 0) return false;
    const int level = static_cast<int>(script->GetLevel(static_cast<uint32_t>(experience)));
    int recipe_index = -1;
    stRecipeInfo* recipe = 0;
    if (level <= 0 || level > 255 ||
        !ResolveOrdinaryRecipe(script, recipe_item_index, recipe_index, recipe) ||
        recipe->required_level > static_cast<unsigned int>(level + 2)) return false;
    CopyRecipeFlags(expected_recipe_flags);
    if (!PlanAutoLearnRecipes(script, experience, desired_recipe_flags) ||
        ((desired_recipe_flags[recipe_index / 8] >> (recipe_index % 8)) & 1u) != 0u) {
        return false;
    }
    desired_recipe_flags[recipe_index / 8] |=
        static_cast<uint8_t>(1u << (recipe_index % 8));
    return BuildExpertJobInfoPacket(user, job_type, experience, giveup_count_,
                                    desired_recipe_flags, notification);
}


bool CCharacExpertJob::BuildExpertJobInfoPacket(
    CUser* user,
    int projected_job_type,
    int projected_expert_exp,
    uint16_t projected_giveup_count,
    const uint8_t projected_recipe_flags[30],
    PacketBuf& destination) const {
    if (!user || projected_job_type < 0 || projected_job_type > 4 ||
        projected_giveup_count > 255u ||
        (projected_job_type != 0 && projected_expert_exp < 0)) {
        return false;
    }

    STExpertJobScript* script = 0;
    std::vector<int> recipe_items;
    std::vector<uint8_t> qualification_levels;
    if (projected_job_type != 0) {
        script = G_CDataManager()->GetExpertJobScript(projected_job_type);
        if (!script || script->expert_job_exp.empty()) {
            return false;
        }
    }
    if (projected_job_type == 1 || projected_job_type == 2 ||
        projected_job_type == 4) {
        if (!projected_recipe_flags) {
            return false;
        }
        for (int recipe_index = 0; recipe_index < 240; ++recipe_index) {
            if (((projected_recipe_flags[recipe_index / 8] >>
                  (recipe_index % 8)) & 1u) == 0u) {
                continue;
            }
            stRecipeInfo* const recipe = script->GetRecipeInfo(recipe_index);
            if (!recipe || recipe->recipe_item_index == 0u ||
                recipe_items.size() >= 255u) {
                return false;
            }
            recipe_items.push_back(
                static_cast<int>(recipe->recipe_item_index));
        }
    }
    if (projected_job_type == 1) {
        const STExpertJobScript::stSupplementalData& supplemental =
            static_cast<const STExpertJobScript&>(*script)
                .GetSupplementalData();
        const int projected_level = static_cast<int>(script->GetLevel(
            static_cast<uint32_t>(projected_expert_exp)));
        if (projected_level <= 0) {
            return false;
        }
        for (std::map<int, STExpertJobScript::stRarityRecipeInfo>::const_iterator
                 recipe = supplemental.rarity_recipes.begin();
             recipe != supplemental.rarity_recipes.end();
             ++recipe) {
            if (recipe->first < 0 || recipe->first > 255 ||
                recipe->second.required_level <= 0) {
                return false;
            }
            if (recipe->second.required_level <= projected_level) {
                if (qualification_levels.size() >= 255u) {
                    return false;
                }
                qualification_levels.push_back(
                    static_cast<uint8_t>(recipe->first));
            }
        }
    }

    PacketGuard candidate;
    if (!candidate.get() || candidate.clear() == 0 ||
        candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_EXPERT_JOB_INFO) != 1 ||
        candidate.put_byte(static_cast<int>(projected_giveup_count)) != 1 ||
        candidate.put_byte(projected_job_type) != 1) {
        return false;
    }
    if (projected_job_type == 3) {
        if (candidate.put_int(disjoint_machine_grade_ + 1) != 1 ||
            candidate.put_int(disjoint_machine_endurance_) != 1) {
            return false;
        }
    } else if (projected_job_type == 1 || projected_job_type == 2 ||
               projected_job_type == 4) {
        if (candidate.put_byte(static_cast<int>(recipe_items.size())) != 1) {
            return false;
        }
        for (std::vector<int>::const_iterator recipe = recipe_items.begin();
             recipe != recipe_items.end();
             ++recipe) {
            if (candidate.put_int(*recipe) != 1) {
                return false;
            }
        }
        if (projected_job_type == 1) {
            if (candidate.put_byte(
                    static_cast<int>(qualification_levels.size())) != 1) {
                return false;
            }
            for (std::vector<uint8_t>::const_iterator qualification =
                     qualification_levels.begin();
                 qualification != qualification_levels.end();
                 ++qualification) {
                if (candidate.put_byte(static_cast<int>(*qualification)) != 1) {
                    return false;
                }
            }
            if (candidate.put_int(static_cast<int>(script->GetLevel(
                    static_cast<uint32_t>(projected_expert_exp)))) != 1 ||
                candidate.put_int(disjoint_machine_endurance_) != 1) {
                return false;
            }
        }
    }
    if (candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        destination.clear() == 0) {
        return false;
    }
    destination.copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


// IDA_EA: 0x832B454
// IDA_NAME: _ZN10expert_job16CCharacExpertJob17SendExpertJobInfoEP5CUser
// DEMANGLED: expert_job::CCharacExpertJob::SendExpertJobInfo(CUser *)
int CCharacExpertJob::SendExpertJobInfo(CUser* user) {
    if (!user) {
        return 0;
    }
    uint8_t recipe_flags[30] = {};
    const int expert_job_type = user->GetCurCharacExpertJobType();
    STExpertJobScript* script = 0;
    if (expert_job_type != 0) {
        script = G_CDataManager()->GetExpertJobScript(expert_job_type);
        if (!PlanAutoLearnRecipes(script,
                                  user->GetCurCharacExpertJobExp(),
                                  recipe_flags)) {
            return 0;
        }
    } else {
        CopyRecipeFlags(recipe_flags);
    }
    PacketGuard packet;
    if (!packet.get() ||
        !BuildExpertJobInfoPacket(user,
                                  expert_job_type,
                                  user->GetCurCharacExpertJobExp(),
                                  giveup_count_,
                                  recipe_flags,
                                  *packet.get())) {
        return 0;
    }
    // Build the whole NOTI205 first.  Auto-learned recipe flags are committed
    // only after the exact target frame is known-good, so allocation or
    // finalization failure leaves the character unchanged.
    if (expert_job_type != 0 && !CommitRecipeFlags(recipe_flags)) {
        return 0;
    }
    // A transport failure cannot undo learned flags. A later synchronized
    // NOTI205 rebuild uses the committed recipe book without consuming again.
    return user->Send(packet) == 1 ? 1 : 0;
}


// IDA_EA: 0x832BD22
// IDA_NAME: _ZN10expert_job16CCharacExpertJobD2Ev
// DEMANGLED: expert_job::CCharacExpertJob::~CCharacExpertJob()
// IDA_EA: 0x832BD52
// IDA_NAME: _ZN10expert_job16CCharacExpertJobD0Ev
// DEMANGLED: expert_job::CCharacExpertJob::~CCharacExpertJob()
CCharacExpertJob::~CCharacExpertJob() {}

// IDA_EA: 0x849F5A0
// IDA_NAME: _ZNK10expert_job16CCharacExpertJob16get_giveup_countEv
// DEMANGLED: expert_job::CCharacExpertJob::get_giveup_count(void)const
int CCharacExpertJob::get_giveup_count() const {
    return giveup_count_;
}


// IDA_EA: 0x849F5AC
// IDA_NAME: _ZN10expert_job16CCharacExpertJob16set_giveup_countEt
// DEMANGLED: expert_job::CCharacExpertJob::set_giveup_count(unsigned short)
CCharacExpertJob* CCharacExpertJob::set_giveup_count(uint16_t giveup_count) {
    alter();
    giveup_count_ = giveup_count;
    return this;
}


// IDA_EA: 0x85D3E66
// IDA_NAME: _ZNK10expert_job16CCharacExpertJob30get_disjoint_machine_enduranceEv
// DEMANGLED: expert_job::CCharacExpertJob::get_disjoint_machine_endurance(void)const
int CCharacExpertJob::get_disjoint_machine_endurance() const {
    return disjoint_machine_endurance_;
}


// IDA_EA: 0x85D3E72
// IDA_NAME: _ZN10expert_job16CCharacExpertJob30set_disjoint_machine_enduranceEi
// DEMANGLED: expert_job::CCharacExpertJob::set_disjoint_machine_endurance(int)
CCharacExpertJob* CCharacExpertJob::set_disjoint_machine_endurance(
    int endurance) {
    alter();
    disjoint_machine_endurance_ = endurance;
    return this;
}


// IDA_EA: 0x85D3E8E
// IDA_NAME: _ZNK10expert_job16CCharacExpertJob26get_disjoint_machine_gradeEv
// DEMANGLED: expert_job::CCharacExpertJob::get_disjoint_machine_grade(void)const
int CCharacExpertJob::get_disjoint_machine_grade() const {
    return disjoint_machine_grade_;
}


// IDA_EA: 0x85D3E9A
// IDA_NAME: _ZN10expert_job16CCharacExpertJob26set_disjoint_machine_gradeEi
// DEMANGLED: expert_job::CCharacExpertJob::set_disjoint_machine_grade(int)
CCharacExpertJob* CCharacExpertJob::set_disjoint_machine_grade(int grade) {
    alter();
    disjoint_machine_grade_ = grade;
    return this;
}


}  // namespace expert_job
