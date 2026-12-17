#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/special_quest_status.h"
#include "old_game/player/core/premium_contract_policy.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"

#include "common/config.h"
#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "common/manager/data_manager.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "old_game/activity/schedule/lucky_character_runtime.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/item_list.h"
#include "infra/log/format/trace.h"
#include "old_data/db/character/load_etc_payload.h"
#include "old_data/PVF/n_quest/quest_parameter_script.h"
#include "old_data/PVF/pvp_mission/pvp_skill_tree_parameter_script.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/progression/career/character_expert_job.h"
#include "old_game/progression/quest/quest_delivery_runtime.h"
#include "old_game/progression/quest/gm_quest_reward_quote.h"
#include "old_game/progression/quest/quest_command_response_protocol.h"
#include "old_game/progression/quest/quest_inventory_transaction.h"
#include "old_game/progression/quest/quest_reward_selection_policy.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "old_game/progression/skill/create_character_skill_abi.h"
#include "old_game/progression/skill/skill_runtime.h"
#include "old_game/player/core/character_growth_tables.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <algorithm>
#include <cstring>

namespace {

bool RewardMatchesUser(const RewardItemInfo& reward, const CUser& user) {
    return quest_reward_selection::MatchesCharacter(
        reward.item_type,
        reward.period,
        user.get_charac_job(),
        user.getCurCharFirstGrowType());
}

void AddScaledRewardItems(const Quest& quest,
                          const CUser& user,
                          int trigger_value,
                          std::vector<std::pair<int, int> >& items) {
    const std::vector<RewardItemInfo>* const rewards =
        CUser::getUserQuestRewardItem(&quest, &user);
    for (std::vector<RewardItemInfo>::const_iterator it = rewards->begin();
         it != rewards->end();
         ++it) {
        if (RewardMatchesUser(*it, user)) {
            items.push_back(std::make_pair(
                it->item_id, trigger_value * it->item_count));
        }
    }

}

int CanDeliverQuestReward(CUser& user,
                          Quest& quest,
                          int& selected_reward_index,
                          int trigger_value,
                          const std::vector<std::pair<int, int> >& give_items) {
    CInventory shadow_inventory;
    InventoryMemory shadow_memory;
    shadow_inventory.SetInventoryMemory(&shadow_memory);
    const CInventory* const inventory = user.getCurCharacInvenRefR();
    if (!inventory || !shadow_inventory.copy_transaction_state(*inventory)) {
        return 1;
    }
    shadow_inventory.set_parent(0);

    if ((quest.trigger_type == 0 || quest.trigger_type == 25) &&
        !shadow_inventory.tryDeleteEventItems(give_items)) {
        return 17;
    }

    if (quest.reward_type != 0) {
        return 0;
    }

    std::vector<std::pair<int, int> > reward_items;
    AddScaledRewardItems(quest, user, trigger_value, reward_items);
    if (shadow_inventory.tryInsertEventItems(reward_items) !=
        static_cast<int>(reward_items.size())) {
        return 4;
    }

    selected_reward_index = quest.ConvertRewardSelectIndex(
        &user, selected_reward_index);
    if (static_cast<int>(quest.light_reward_items.size()) <=
        selected_reward_index) {
        return 21;
    }
    if (selected_reward_index < 0 || selected_reward_index == 0xffff) {
        return 0;
    }

    const RewardItemInfo& item =
        quest.light_reward_items[selected_reward_index];
    Inven_Item inventory_item;
    inventory_item.item_id_ = item.item_id;
    G_CDataManager()->get_item_list()->create_item(
        static_cast<ENUM_ITEM_CREATE_TYPE>(4),
        inventory_item,
        trigger_value * item.item_count);
    return shadow_inventory.tryInsertItemIntoInventory(inventory_item) == -1
               ? 4
               : 0;
}

// CMD34_LEGACY_BODY_LEDGER: retained deletion tuples proven by target reads
// 0x00B29DBC/0x00B29DC8/0x00B29DD4.  The enclosing response writer owns the
// header, status, error state and atomic finalize/commit boundary.
void PutDeletedItemData(PacketGuard& packet,
                        const std::vector<int>& deleted_slots) {
    for (std::vector<int>::const_iterator it = deleted_slots.begin();
         it != deleted_slots.end();) {
        packet.put_byte(*it++);
        packet.put_short(*it++);
        packet.put_int(*it++);
    }
}

// CMD34_LEGACY_BODY_LEDGER: retained inserted-item projection consumed by
// target reads 0x00B29F7D..0x00B29FC1.  Do not infer or reorder its item tail.
void PutInsertedItemData(PacketGuard& packet,
                         const CInventory& inventory,
                         const std::vector<int>& inserted_slots) {
    for (std::vector<int>::const_iterator it = inserted_slots.begin();
         it != inserted_slots.end();) {
        const int slot = *it++;
        const int item_id = *it++;
        const int unique_id = *it++;
        packet.put_short(slot);
        packet.put_int(item_id);
        packet.put_int(unique_id);

        // Money is represented by the synthetic (slot=0,item=0) tuple.  It
        // has no inventory record; reading main-inventory slot zero here can
        // serialize unrelated state and was one of the detached-preview crash
        // paths.  The target still consumes the common seven-byte item tail.
        if (item_id == 0) {
            packet.put_byte(0);
            packet.put_short(0);
            packet.put_int(0);
            continue;
        }

        const CItem* const item = G_CDataManager()->find_item(item_id);
        int inventory_type = 1;
        if (item && item->vtable_->is_avatar_item(item)) {
            inventory_type = 2;
        } else if (item && item->vtable_->is_creature_item(item) &&
                   item->vtable_->get_item_type(item) ==
                       oldsrv::config::kEquipmentTypeCreature) {
            inventory_type = 3;
        }
        const Inven_Item inserted = inventory.GetInvenSlot(inventory_type,
                                                            slot);
        packet.put_byte(inserted.amplify_option_.getAbilityType());
        packet.put_short(inserted.amplify_option_.getAbilityValue());
        packet.put_int(item && item->is_stackable()
                           ? inserted.avatar_select_
                           : 0);
    }
}

struct QuestSkillTreeChange {
    uint8_t result_slot;
    uint8_t skill_id;
    uint8_t skill_level;
};

void CalculateQuestBasicReward(CUser& user,
                               Quest& quest,
                               int& reward_exp,
                               int& reward_gold,
                               int& reward_quest_point,
                               int& reward_quest_piece,
                               int& premium_bonus_exp,
                               int& seria_buff_bonus_exp) {
    // compute_quest_basic_reward_exp also publishes its premium/Seria bonus
    // fields.  The CMD34 planner must stay side-effect free until the exact
    // response has committed, so reproduce its arithmetic and return those
    // two publication values separately.
    unsigned int base_reward_exp = 0u;
    if (quest.quest_grade != 4) {
        const int level_difference =
            user.get_charac_level() - quest.minimum_level;
        int level_penalty = 100;
        if (quest.value_130 != 1) {
            level_penalty = user.compute_level_penalty(level_difference);
        }
        QuestParameterScript* const parameters =
            G_CDataManager()->get_quest_parameter_script();
        const int reward_weight = parameters->getRewardWeight(
            static_cast<char>(quest.difficulty));
        const int reward_level = (quest.event || quest.value_130)
            ? user.get_charac_level()
            : quest.minimum_level;
        base_reward_exp = static_cast<unsigned int>(
            parameters->getRewardExp(reward_level));
        base_reward_exp = static_cast<unsigned int>(
            level_penalty *
            (reward_weight * static_cast<int>(base_reward_exp) / 100) /
            100);
    }

    premium_bonus_exp = 0;
    if (user.isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(
            premium_contract::kGrowthContractPremiumType))) {
        premium_bonus_exp = static_cast<int>(
            static_cast<long double>(base_reward_exp) *
            (static_cast<long double>(user.getAddExpRateFromPremium(
                 static_cast<ENUM_PREMIUM_TYPE>(
                     premium_contract::kGrowthContractPremiumType))) /
             100.0L));
    }
    const STExpReward growth_power_reward =
        user.get_growth_power_exp_reward();
    seria_buff_bonus_exp = static_cast<int>(
        static_cast<long double>(base_reward_exp) *
        (static_cast<long double>(
             growth_power_reward.gained_exp_bonus_rate) /
         100.0L));
    const int lucky_bonus_rate =
        lucky_character::QuestExpBonusPercent(&user);
    const int lucky_bonus_exp = lucky_bonus_rate > 0
        ? static_cast<int>(static_cast<long double>(base_reward_exp) *
                           lucky_bonus_rate / 100.0L)
        : 0;
    reward_exp = static_cast<int>(base_reward_exp) + premium_bonus_exp +
                 seria_buff_bonus_exp + lucky_bonus_exp;
    reward_gold = user.compute_quest_basic_reward_gold(&quest);
    int abuse_penalty = static_cast<int>(
        static_cast<unsigned int>(user.getCurCharacHelpAbuseComputedRatio()) /
        10000u);
    if (abuse_penalty > 100) {
        abuse_penalty = 100;
    }
    const QuestParameterScript* const parameters =
        G_CDataManager()->get_quest_parameter_script();
    if (parameters->bal_kun_penalty < abuse_penalty) {
        reward_exp = (100 - abuse_penalty) * reward_exp / 100;
        reward_gold = (100 - abuse_penalty) * reward_gold / 100;
    }
    reward_quest_point = quest.quest_point;
    reward_quest_piece = quest.quest_piece;
}

bool AppendSkillTreeChange(std::vector<QuestSkillTreeChange>& changes,
                           int result_slot,
                           int skill_id,
                           int skill_level) {
    if (result_slot <= 0 || result_slot > 0xff ||
        skill_id < 0 || skill_id > 0xff ||
        skill_level < 0 || skill_level > 0xff ||
        changes.size() >= 0xffu) {
        return false;
    }
    const QuestSkillTreeChange change = {
        static_cast<uint8_t>(result_slot),
        static_cast<uint8_t>(skill_id),
        static_cast<uint8_t>(skill_level)};
    changes.push_back(change);
    return true;
}

bool PlanGrowTypeSkillChanges(
    CUser& user,
    unsigned char first_grow_type,
    unsigned char second_grow_type,
    SkillSlot& skill_projection,
    std::vector<QuestSkillTreeChange> (&changes)[2]) {
    if (first_grow_type > 5u || second_grow_type > 2u) {
        return false;
    }

    const int character_job = user.get_charac_job();
    if (character_job < 0 ||
        character_job >= oldsrv::config::kCharacterJobCount) {
        return false;
    }
    CCharacList* const character_list =
        G_CDataManager()->get_character_list();
    if (!character_list) {
        return false;
    }
    CCharacter* const character =
        &character_list->characters_[character_job];
    if (!character->is_valid_first_grow_type(first_grow_type)) {
        return false;
    }

    std::vector<std::pair<int, int> > give_skills;
    int give_skill_result = 0;
    if (G_GameWorld()->IsPvPSkilTreeChannel()) {
        give_skill_result = 1;
    } else {
        if (second_grow_type != 0u) {
            give_skill_result = character->get_give_skill(
                first_grow_type, second_grow_type, give_skills, 2u);
        } else {
            skill_projection.clear_all_skills_both();
            skill_projection.set_parent(&user);
            addSkillOnCreateCharacter(
                skill_projection.get_mastered_skill_tree(ENUM_SKILL_TREE_0),
                user.get_charac_job());
            addSkillOnCreateCharacter(
                skill_projection.get_mastered_skill_tree(ENUM_SKILL_TREE_1),
                user.get_charac_job());
            give_skill_result = character->get_give_skill(
                first_grow_type, 0, give_skills, 1u);
        }
    }
    if (give_skill_result != 1) {
        return false;
    }

    if (second_grow_type != 0u) {
        std::vector<int> configured_skill_indices;
        if (!character->get_awakening_skill_indices(
                first_grow_type,
                second_grow_type,
                configured_skill_indices) ||
            configured_skill_indices.empty()) {
            return false;
        }
        for (std::vector<std::pair<int, int> >::const_iterator it =
                 give_skills.begin();
             it != give_skills.end(); ++it) {
            if (std::find(configured_skill_indices.begin(),
                          configured_skill_indices.end(),
                          it->first) == configured_skill_indices.end()) {
                return false;
            }
        }
    }

    NormalizeAutomaticGiveSkillLevels(
        &user,
        user.get_charac_job(),
        first_grow_type,
        second_grow_type,
        give_skills);
    for (int tree = 0; tree != 2; ++tree) {
        for (std::vector<std::pair<int, int> >::const_iterator it =
                 give_skills.begin();
             it != give_skills.end();
             ++it) {
            const int changed = skill_projection.project_growtype_skill(
                user.get_charac_job(),
                it->first,
                it->second,
                tree == 0 ? ENUM_SKILL_TREE_0 : ENUM_SKILL_TREE_1);
            if (changed > 0 &&
                !AppendSkillTreeChange(changes[tree],
                                       changed,
                                       it->first,
                                       it->second)) {
                return false;
            }
        }
    }
    return true;
}

bool PlanExpertJobSkillChanges(
    CUser& user,
    int expert_job_type,
    SkillSlot& skill_projection,
    std::vector<QuestSkillTreeChange> (&changes)[2],
    STExpertJobScript*& script) {
    if (expert_job_type < 0 || expert_job_type > 0xff ||
        !user.getCurCharacR()) {
        return false;
    }
    script = G_CDataManager()->GetExpertJobScript(expert_job_type);
    if (!script) {
        return true;
    }
    if (!user.GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0))) {
        return false;
    }
    for (int tree = 0; tree != 2; ++tree) {
        for (std::vector<std::pair<int, int> >::const_iterator it =
                 script->unknown_exp_pairs.begin();
             it != script->unknown_exp_pairs.end();
             ++it) {
            const int changed = skill_projection.project_growtype_skill(
                user.get_charac_job(),
                it->first,
                it->second,
                tree == 0 ? ENUM_SKILL_TREE_0 : ENUM_SKILL_TREE_1);
            if (changed > 0 &&
                !AppendSkillTreeChange(changes[tree],
                                       changed,
                                       it->first,
                                       it->second)) {
                return false;
            }
        }
    }
    return true;
}

void PutSkillTreeChanges(
    PacketGuard& packet,
    const std::vector<QuestSkillTreeChange> (&changes)[2]) {
    for (int tree = 0; tree != 2; ++tree) {
        packet.put_byte(static_cast<int>(changes[tree].size()));
        for (std::vector<QuestSkillTreeChange>::const_iterator it =
                 changes[tree].begin();
             it != changes[tree].end();
             ++it) {
            packet.put_byte(it->result_slot);
            packet.put_byte(it->skill_id);
            packet.put_byte(it->skill_level);
        }
    }
}

}  // namespace

namespace gm_quest_reward {


bool QuoteBasic(CUser* user, uint16_t quest_id, BasicQuote* output) {
    if (!user || !output || !G_CDataManager() || !user->getCurCharacQuestR() ||
        user->get_charac_level() <= 0 ||
        user->get_charac_level() > oldsrv::config::kCharacterLevelMaximum) {
        return false;
    }
    Quest* const quest = G_CDataManager()->find_quest(quest_id);
    QuestParameterScript* const parameters =
        G_CDataManager()->get_quest_parameter_script();
    if (!quest || !parameters || quest->minimum_level < 0 ||
        quest->minimum_level > oldsrv::config::kCharacterLevelMaximum ||
        quest->quest_point < 0 ||
        quest->quest_piece < 0) {
        return false;
    }
    BasicQuote candidate = {};
    CalculateQuestBasicReward(*user, *quest, candidate.experience,
                              candidate.gold, candidate.quest_points,
                              candidate.quest_pieces,
                              candidate.premium_bonus_experience,
                              candidate.seria_bonus_experience);
    if (candidate.experience < 0 || candidate.gold < 0 ||
        candidate.quest_points < 0 || candidate.quest_pieces < 0 ||
        candidate.premium_bonus_experience < 0 ||
        candidate.seria_bonus_experience < 0) {
        return false;
    }
    *output = candidate;
    return true;
}


}  // namespace gm_quest_reward

// IDA_EA: 0x866E3E2
// IDA_NAME: _ZN5CUser30compute_quest_basic_reward_expEP5Quest
// DEMANGLED: CUser::compute_quest_basic_reward_exp(Quest *)
unsigned int CUser::compute_quest_basic_reward_exp(Quest* quest) {
    if (quest->quest_grade == 4) {
        return 0;
    }

    const int level_difference = get_charac_level() - quest->minimum_level;
    int level_penalty = 100;
    if (quest->value_130 != 1) {
        level_penalty = compute_level_penalty(level_difference);
    }

    QuestParameterScript* const parameters =
        G_CDataManager()->get_quest_parameter_script();
    const int reward_weight = parameters->getRewardWeight(
        static_cast<char>(quest->difficulty));
    const int reward_level = (quest->event || quest->value_130)
        ? get_charac_level()
        : quest->minimum_level;
    unsigned int reward_exp = static_cast<unsigned int>(
        parameters->getRewardExp(reward_level));
    reward_exp = static_cast<unsigned int>(
        level_penalty * (reward_weight * static_cast<int>(reward_exp) / 100) /
        100);

    int premium_bonus_exp = 0;
    if (isAffectedPremium(static_cast<ENUM_PREMIUM_TYPE>(
            premium_contract::kGrowthContractPremiumType))) {
        premium_bonus_exp = setPremiumBonusExp(
            reward_exp,
            getAddExpRateFromPremium(static_cast<ENUM_PREMIUM_TYPE>(
                premium_contract::kGrowthContractPremiumType)));
    }

    const STExpReward growth_power_reward = get_growth_power_exp_reward();
    const int seria_buff_bonus_exp = static_cast<int>(
        static_cast<long double>(reward_exp) *
        (static_cast<long double>(
             growth_power_reward.gained_exp_bonus_rate) /
         100.0L));
    set_charac_seria_buf_bonus_exp(seria_buff_bonus_exp);
    const int lucky_bonus_rate =
        lucky_character::QuestExpBonusPercent(this);
    const int lucky_bonus_exp = lucky_bonus_rate > 0
        ? static_cast<int>(static_cast<long double>(reward_exp) *
                           lucky_bonus_rate / 100.0L)
        : 0;
    return static_cast<unsigned int>(
        seria_buff_bonus_exp + premium_bonus_exp + reward_exp +
        lucky_bonus_exp);
}

// IDA_EA: 0x866E5E6
// IDA_NAME: _ZN5CUser31compute_quest_basic_reward_goldEP5Quest
// DEMANGLED: CUser::compute_quest_basic_reward_gold(Quest *)
int CUser::compute_quest_basic_reward_gold(Quest* quest) {
    if (quest->reward_type != 0 && quest->reward_type != 25) {
        return 0;
    }

    bool has_gold_reward = false;
    for (std::vector<RewardItemInfo>::const_iterator it =
             quest->reward_items.begin();
         it != quest->reward_items.end();
         ++it) {
        if (it->item_id == 0) {
            has_gold_reward = true;
            break;
        }
    }
    if (!has_gold_reward) {
        return 0;
    }

    const int level_difference = get_charac_level() - quest->minimum_level;
    int level_penalty = 100;
    int reward_level = get_charac_level();
    if (quest->value_130 != 1) {
        level_penalty = compute_level_penalty(level_difference);
        reward_level = quest->minimum_level;
    }

    QuestParameterScript* const parameters =
        G_CDataManager()->get_quest_parameter_script();
    const int reward_gold = parameters->getRewardGold(reward_level);
    return quest->gold_multiple * (level_penalty * reward_gold / 100) / 100;
}

// IDA_EA: 0x866E7A8
// IDA_NAME: _ZN5CUser18quest_basic_rewardEP5QuestRiS2_S2_S2_b
// DEMANGLED: CUser::quest_basic_reward(Quest *,int &,int &,int &,int &,bool)
int CUser::quest_basic_reward(Quest* quest,
                              int& reward_exp,
                              int& reward_gold,
                              int& reward_quest_point,
                              int& reward_quest_piece,
                              bool suppress_packets) {
    reward_exp = static_cast<int>(compute_quest_basic_reward_exp(quest));
    reward_gold = compute_quest_basic_reward_gold(quest);

    int abuse_penalty = static_cast<int>(
        static_cast<unsigned int>(getCurCharacHelpAbuseComputedRatio()) /
        10000u);
    if (abuse_penalty > 100) {
        abuse_penalty = 100;
    }

    const QuestParameterScript* const parameters =
        G_CDataManager()->get_quest_parameter_script();
    if (parameters->bal_kun_penalty < abuse_penalty) {
        reward_exp = (100 - abuse_penalty) * reward_exp / 100;
        reward_gold = (100 - abuse_penalty) * reward_gold / 100;
    }

    reward_quest_point = quest->quest_point;
    if (reward_quest_point > 0) {
        incQuestPoint(reward_quest_point, quest->quest_index, suppress_packets);
    }

    reward_quest_piece = quest->quest_piece;
    if (reward_quest_piece > 0) {
        incQuestPiece(reward_quest_piece,
                      quest->quest_index,
                      suppress_packets);
    }
    return reward_quest_piece;
}

// IDA_EA: 0x866E914
// IDA_NAME: _ZN5CUser22getUserQuestRewardItemEPK5QuestPKS_
// DEMANGLED: CUser::getUserQuestRewardItem(Quest const*,CUser const*)
const std::vector<RewardItemInfo>* CUser::getUserQuestRewardItem(
    const Quest* quest,
    const CUser* user) {
    if (!quest->clear_reward_items.empty()) {
        if (quest->value_e8 == 1) {
            for (std::vector<int>::const_iterator it =
                     quest->clear_reward_items.begin();
                 it != quest->clear_reward_items.end();
                 ++it) {
                if (user->getCurCharacQuestR()->isClearQuest(
                        static_cast<unsigned int>(*it))) {
                    return &quest->reward_select_items;
                }
            }
        } else {
            std::vector<int>::const_iterator it =
                quest->clear_reward_items.begin();
            for (; it != quest->clear_reward_items.end(); ++it) {
                if (!user->getCurCharacQuestR()->isClearQuest(
                        static_cast<unsigned int>(*it))) {
                    break;
                }
            }
            if (it == quest->clear_reward_items.end()) {
                return &quest->reward_select_items;
            }
        }
    }
    return &quest->reward_items;
}

// IDA_EA: 0x86645A4
// IDA_NAME: _ZN5CUser23eventDeliveryQuestClearEiiRSt6vectorISt4pairIiiESaIS2_EEiii
// DEMANGLED: CUser::eventDeliveryQuestClear(int,int,std::vector<std::pair<int,int> > &,int,int,int)
int CUser::eventDeliveryQuestClear(
    int quest_index,
    int /*trigger_value*/,
    std::vector<std::pair<int, int> >& reward_items,
    int reward_exp,
    int reward_gold,
    int reward_quest_point) {
    QuestClearDeliveryMsg message;
    message.setBaseData(1,
                        static_cast<unsigned int>(get_acc_id()),
                        getCurCharacNo(),
                        GetServerGroupToPvP());
    message.quest_index = quest_index;
    message.reward_exp = reward_exp;
    message.reward_gold = reward_gold;
    message.reward_quest_point = reward_quest_point;
    message.items = &reward_items;
    return GlobalData::s_event_manager->eventDeliveryNotify(
        message.delivery_type,
        message);
}

// IDA_EA: 0x866EA92
// IDA_NAME: _ZN5CUser12quest_rewardEiii
// DEMANGLED: CUser::quest_reward(int,int,int)


int CUser::quest_reward(int quest_index, int selected_reward_index, int trigger_value) {
  if (expert_job_giveup::HasPendingUser(this)) {
    return 19;
  }
  if (quest_index < 0 || quest_index > 0xffff) {
    return 21;
  }
  PacketGuard response;
  quest_command_response::QuestFinishResponseWriter response_writer(*response.get());
  if (!response_writer.Begin(static_cast<uint16_t>(quest_index))) {
    return 1;
  }
  PacketGuard packet(response_writer.packet());

  UserQuest* const user_quest = getCurCharacQuestR();
  if (!user_quest) {
    return 1;
  }
  if (!user_quest->check_cond_clear(quest_index)) {
    return 22;
  }

  Quest* const quest = G_CDataManager()->find_quest(quest_index);
  if (!quest) {
    return 21;
  }
  // Account-wide completion must enter through its durable reward-plan
  // outbox.  The current formal item/creature/growth producer spans several
  // asynchronous persistence domains, so a direct call remains fail-closed
  // even if a future caller bypasses CUser::quest_action.
  if (quest->account_quest) {
    return 22;
  }
  if (!IsGameMasterMode() && !quest->isRepeatableQuest() && user_quest->isClearQuest(quest_index)) {
    return 22;
  }
  if (quest->quest_grade != 4 && trigger_value != 1) {
    return 22;
  }

  // finish_quest has no fallible write after these two predicates.  Prove
  // them before planning any reward so a successful reward can never remain
  // replayable because the quest could not be retired.
  int finishing_slot = -1;
  for (int slot = 0; slot != 20; ++slot) {
    if (user_quest->play_quest[slot] == static_cast<uint32_t>(quest_index)) {
      finishing_slot = slot;
      break;
    }
  }
  if (finishing_slot < 0) {
    return 19;
  }
  if (user_quest->play_quest_trigger[finishing_slot] != 0u) {
    return 22;
  }

  switch (quest->reward_type) {
  case 0:
  case 1:
  case 2:
  // PVF [hell challenge]: entitlement is the normal completed quest
  // bit read by CheckClearQuestHellParty, not an item-selection row.
  // CN CMD34 consumes no reward tail and opens event 356 for type 3.
  case 3:
  case 10:
  case 20:
  case 21:
  case 22:
  // Native title-book reward. CMD34 has no item rows for this type;
  // the dependent achievement handles insertion after completion.
  case 24:
  case 25:
    break;
  default:
    return 22;
  }

  CInventory* const live_inventory = getCurCharacInvenW();
  if (!live_inventory) {
    return 1;
  }

  if (quest->trigger_type < 0 || quest->trigger_type > 0xff) {
    return 22;
  }
  if (quest->reward_type == 21 && (quest->value_c0 < 0 || quest->value_c0 > 0xffff)) {
    return 22;
  }

  std::vector<std::pair<int, int>> give_items;
  if (quest->trigger_type == 0 || quest->trigger_type == 25) {
    for (std::vector<std::pair<int, int>>::const_iterator it = quest->reward_select_pairs.begin();
         it != quest->reward_select_pairs.end();
         ++it) {
      give_items.push_back(std::make_pair(it->first, trigger_value * it->second));
    }
    if (!getCurCharacInvenR()->CheckNeedItemList(give_items)) {
      return 17;
    }
  }

  const bool needs_inventory_preflight =
      !((quest->trigger_type != 0 && quest->reward_type != 0 && quest->trigger_type != 25) ||
        quest->reward_type == 25);
  if (needs_inventory_preflight) {
    const int preflight_result =
        CanDeliverQuestReward(*this, *quest, selected_reward_index, trigger_value, give_items);
    if (preflight_result) {
      return preflight_result;
    }
  }

  int reward_exp = 0;
  int reward_gold = 0;
  int reward_quest_point = 0;
  int reward_quest_piece = 0;
  int planned_premium_bonus_exp = 0;
  int planned_seria_buff_bonus_exp = 0;
  CalculateQuestBasicReward(*this,
                            *quest,
                            reward_exp,
                            reward_gold,
                            reward_quest_point,
                            reward_quest_piece,
                            planned_premium_bonus_exp,
                            planned_seria_buff_bonus_exp);

  bool equipment_changed = false;
  std::vector<int> deleted_slots;
  std::vector<int> inserted_slots;
  int deleted_count = 0;
  int inserted_count = 0;
  unsigned long requested_money = 0;
  unsigned long inserted_money = 0;
  std::vector<std::pair<int, int>> reward_items;

  const bool has_inventory_transition =
      ((quest->trigger_type == 0 || quest->trigger_type == 25) && quest->reward_type != 25) ||
      quest->reward_type == 0;
  quest_inventory_transaction::QuestInventoryTransaction inventory_plan;
  if (has_inventory_transition && !inventory_plan.Begin(*this)) {
    return 1;
  }

  if ((quest->trigger_type == 0 || quest->trigger_type == 25) && quest->reward_type != 25) {
    if (getGmQuestFlag()) {
      deleted_count = 0;
    } else {
      deleted_count = inventory_plan.DeleteEventItems(give_items,
                                                      deleted_slots,
                                                      equipment_changed,
                                                      static_cast<eMoneySubReason>(4),
                                                      static_cast<eItemDelReason>(4));
      if (!deleted_count) {
        return 17;
      }
    }
    if (deleted_count > 0xff || deleted_slots.size() != static_cast<size_t>(deleted_count) * 3u) {
      return 1;
    }
    for (std::vector<int>::const_iterator it = deleted_slots.begin(); it != deleted_slots.end();) {
      const int item_space = *it++;
      const int slot = *it++;
      (void)*it++;
      if (item_space < 0 || item_space > 0xff || slot < 0 || slot > 0xffff) {
        return 1;
      }
    }
  }

  if (quest->reward_type == 0) {
    const int money_limit = carry_gold::LimitForUser(
        this, G_CDataManager()->GetMoneyLimitPerLevel(get_charac_level(), get_acc_name()));
    int current_money = getCurCharacInvenR()->get_money();
    AddScaledRewardItems(*quest, *this, trigger_value, reward_items);
    if (selected_reward_index >= 0 &&
        static_cast<int>(quest->light_reward_items.size()) > selected_reward_index) {
      const RewardItemInfo& selected = quest->light_reward_items[selected_reward_index];
      reward_items.push_back(std::make_pair(selected.item_id, trigger_value * selected.item_count));
    }
    for (std::vector<std::pair<int, int>>::iterator it = reward_items.begin();
         it != reward_items.end();
         ++it) {
      if (it->first != 0) {
        continue;
      }

      const unsigned long money_reward = static_cast<unsigned long>(trigger_value * reward_gold);
      requested_money += money_reward;
      if (money_limit - static_cast<int>(money_reward) < current_money) {
        if (current_money >= money_limit) {
          it->second = 0;
        } else {
          const int available = money_limit - current_money;
          it->second = available;
          inserted_money += static_cast<unsigned long>(available);
          current_money = money_limit;
        }
      } else {
        current_money += static_cast<int>(money_reward);
        inserted_money += money_reward;
        it->second = static_cast<int>(money_reward);
      }
    }

    inserted_count = inventory_plan.InsertEventItems(reward_items,
                                                     inserted_slots,
                                                     static_cast<eMoneyAddReason>(3),
                                                     static_cast<eItemAddReason>(8));
    if (inserted_count < 0 || inserted_count > 0xff ||
        inserted_count != static_cast<int>(reward_items.size()) ||
        inserted_slots.size() != static_cast<size_t>(inserted_count) * 3u) {
      return 4;
    }
    for (std::vector<int>::const_iterator it = inserted_slots.begin();
         it != inserted_slots.end();) {
      const int slot = *it++;
      (void)*it++;
      (void)*it++;
      if (slot < 0 || slot > 0xffff) {
        return 1;
      }
    }
  }

  SkillSlot* const live_skills = getCurCharacSkillW();
  SkillSlot skill_snapshot = live_skills ? SkillSlot(*live_skills) : SkillSlot();
  SkillSlot skill_projection(skill_snapshot);
  // SkillSlot's official projection path resolves the active tree through
  // its owner.  Keep the copied tree detached from live storage, but retain
  // the CUser owner needed by get_skillslot_no()/GetSkillTreeIndex().
  skill_projection.set_parent(this);
  std::vector<QuestSkillTreeChange> skill_changes[2];
  STExpertJobScript* expert_job_script = 0;
  unsigned char planned_first_grow_type = 0u;
  unsigned char planned_second_grow_type = 0u;

  if (quest->reward_type == 1 || quest->reward_type == 2) {
    if (!live_skills || quest->value_c0 < 0 || quest->value_c0 > 0xff) {
      return 22;
    }
    planned_first_grow_type = quest->reward_type == 1
                                  ? static_cast<unsigned char>(quest->value_c0)
                                  : static_cast<unsigned char>(getCurCharFirstGrowType());
    planned_second_grow_type = quest->reward_type == 2
                                   ? static_cast<unsigned char>(quest->value_c0)
                                   : static_cast<unsigned char>(getCurCharSecondGrowType());
    const int character_job = get_charac_job();
    CCharacList* const character_list = G_CDataManager()->get_character_list();
    if (!character_list || character_job < 0 ||
        character_job >= oldsrv::config::kCharacterJobCount ||
        quest->checkPossibleJob(static_cast<ENUM_CHARACTERJOB>(character_job)) != 1) {
      return 22;
    }
    // The accepted quest supplies the growth reward.  The CN character
    // script's older quest bindings do not identify every current quest:
    // swordman's first binding is 0, while its live promotion quest is
    // 7803.  Keep job and growth validation without requiring that ID.
    if (planned_first_grow_type == 0u ||
        (quest->reward_type == 2 && planned_second_grow_type == 0u)) {
      return 22;
    }
    if (!PlanGrowTypeSkillChanges(*this,
                                  planned_first_grow_type,
                                  planned_second_grow_type,
                                  skill_projection,
                                  skill_changes)) {
      return 22;
    }
  }

  if (quest->reward_type == 20) {
    if (!live_skills || get_charac_level() < quest->minimum_level ||
        !PlanExpertJobSkillChanges(
            *this, quest->value_c0, skill_projection, skill_changes, expert_job_script)) {
      return 22;
    }
  }

  int projected_extra_slots = GetCurExEquipSlotStat();
  if (quest->reward_type == 22) {
    if (quest->value_c0 < 0 || quest->value_c0 > 0xff) {
      return 22;
    }
    if (quest->value_c0 == 21) {
      if (projected_extra_slots == 0 || projected_extra_slots == 2) {
        ++projected_extra_slots;
      }
    } else if (quest->value_c0 == 22 && projected_extra_slots <= 1) {
      projected_extra_slots += 2;
    }
    if (projected_extra_slots < 0 || projected_extra_slots > 0xff) {
      return 22;
    }
  }

  std::vector<std::pair<int, int>> creature_rewards;
  const CItem* creature_reward_item = 0;
  if (quest->reward_type == 25) {
    AddScaledRewardItems(*quest, *this, trigger_value, creature_rewards);
    if (selected_reward_index >= 0 &&
        static_cast<int>(quest->light_reward_items.size()) > selected_reward_index) {
      const RewardItemInfo& selected = quest->light_reward_items[selected_reward_index];
      creature_rewards.push_back(
          std::make_pair(selected.item_id, trigger_value * selected.item_count));
    }
    if (creature_rewards.size() != 1u) {
      return 22;
    }
    creature_reward_item = G_CDataManager()->find_item(creature_rewards.front().first);
    if (!creature_reward_item ||
        creature_reward_item->vtable_->get_item_type(creature_reward_item) !=
            oldsrv::config::kEquipmentTypeCreature) {
      return 22;
    }
  }

  // Reserve every fallible publication resource before the response codec.
  // Avatar manager reservations remain reversible until Commit/Publish;
  // creature DB streams and history capacity are only published after the
  // quest itself has retired.
  if (has_inventory_transition && !inventory_plan.Prepare()) {
    return 1;
  }

  packet.put_byte(quest->trigger_type);
  packet.put_int(reward_exp);
  if (quest->trigger_type == 0 || quest->trigger_type == 25) {
    if (quest->reward_type == 25) {
      packet.put_byte(1);
      packet.put_byte(7);
      packet.put_short(0);
      packet.put_int(0);
    } else {
      packet.put_byte(deleted_count);
      if (deleted_count > 0) {
        PutDeletedItemData(packet, deleted_slots);
      }
    }
  }

  if (!response_writer.BeginRewardBody(static_cast<uint8_t>(quest->reward_type))) {
    return 1;
  }
  if (quest->reward_type == 0) {
    packet.put_byte(inserted_count);
    if (inserted_count > 0) {
      PutInsertedItemData(packet, inventory_plan.desired_inventory(), inserted_slots);
    }
  }

  if (quest->reward_type == 1 || quest->reward_type == 2 || quest->reward_type == 20) {
    packet.put_byte(quest->value_c0);
    PutSkillTreeChanges(packet, skill_changes);
  }

  if (quest->reward_type == 21) {
    packet.put_short(quest->value_c0);
  }

  if (quest->reward_type == 22) {
    packet.put_byte(projected_extra_slots);
    packet.put_byte(quest->value_c0);
  }

  if (!response_writer.Commit()) {
    return 1;
  }

  // Source-freeze invariant: every projection and codec rejection is above
  // this line.  The bounded owner commit below keeps restorable snapshots;
  // notifications, history and DB publication remain after quest retirement.
  const int previous_first_grow_type = getCurCharFirstGrowType();
  const int previous_second_grow_type = getCurCharSecondGrowType();
  const int previous_expert_job_type = GetCurCharacExpertJobType();
  const int previous_expert_job_exp = GetCurCharacExpertJobExp();
  const int previous_extra_slots = GetCurExEquipSlotStat();
  const uint32_t previous_urgent_quest = user_quest->urgent_quest_index;
  const bool quest_was_clear = user_quest->isClearQuest(quest_index) != 0;

  const bool commits_skill_projection =
      quest->reward_type == 1 || quest->reward_type == 2 || quest->reward_type == 20;

  if (has_inventory_transition) {
    if (!inventory_plan.Commit()) {
      return 1;
    }
  }

  if (commits_skill_projection) {
    skill_projection.set_parent(this);
    *live_skills = skill_projection;
  }
  if (quest->reward_type == 1 || quest->reward_type == 2) {
    setCurCharGrowthType(static_cast<char>(planned_first_grow_type),
                         static_cast<char>(planned_second_grow_type));
  }
  if (quest->reward_type == 20) {
    SetCurCharacExpertJobType(quest->value_c0);
    if (expert_job_script) {
      SetCurCharacExpertJobExp(0);
    }
  }
  if (quest->reward_type == 22) {
    SetCurExpEquipSlotStat(static_cast<char>(projected_extra_slots));
  }

  const auto rollback_owner_state = [&]() {
    if (has_inventory_transition) {
      (void)inventory_plan.Rollback();
    }
    if (commits_skill_projection) {
      *live_skills = skill_snapshot;
    }
    if (quest->reward_type == 1 || quest->reward_type == 2) {
      setCurCharGrowthType(static_cast<char>(previous_first_grow_type),
                           static_cast<char>(previous_second_grow_type));
    }
    if (quest->reward_type == 20) {
      SetCurCharacExpertJobType(previous_expert_job_type);
      SetCurCharacExpertJobExp(previous_expert_job_exp);
    }
    if (quest->reward_type == 22) {
      SetCurExpEquipSlotStat(static_cast<char>(previous_extra_slots));
    }
  };

  const auto rollback_finished_quest = [&]() {
    user_quest->play_quest[finishing_slot] = static_cast<uint32_t>(quest_index);
    user_quest->play_quest_trigger[finishing_slot] = 0u;
    user_quest->urgent_quest_index = previous_urgent_quest;
    if (!quest_was_clear && user_quest->isClearQuest(quest_index)) {
      user_quest->resetClearQuest(quest_index);
    }
  };

  if (user_quest->finish_quest(quest_index) != 0) {
    rollback_owner_state();
    return 22;
  }

  // Creature methods validate and prepare their DB stream before their first
  // mutation.  Therefore a false result is still rollback-safe and emits no
  // notification/DB work; successful publication occurs only after the quest
  // has been retired.
  user_creature::CCreatureMgr* const creature_manager = live_inventory->GetCreatureMgrW();
  if (quest->reward_type == 10 && quest->value_c0 > 0 &&
      (!creature_manager || !creature_manager->Evolute(quest->value_c0, quest->value_fc, false))) {
    rollback_finished_quest();
    rollback_owner_state();
    return 22;
  }
  if (quest->reward_type == 25 &&
      (!creature_manager ||
       !creature_manager->EventEvoluteCreature(
           creature_rewards.front().first, quest->value_fc, creature_rewards.front().second))) {
    rollback_finished_quest();
    rollback_owner_state();
    return 22;
  }

  if (has_inventory_transition) {
    inventory_plan.Publish();
  }

  // The successful completion mutated the R-returned quest object. Its
  // clear save flag does not set CUser's independent save-quest gate.
  enableSaveQuest();

  if (reward_quest_point > 0) {
    incQuestPoint(reward_quest_point, quest->quest_index, false);
  }
  if (reward_quest_piece > 0) {
    incQuestPiece(reward_quest_piece, quest->quest_index, false);
  }

  setPremiumBonusExp(static_cast<unsigned int>(planned_premium_bonus_exp), 100);
  set_charac_seria_buf_bonus_exp(planned_seria_buff_bonus_exp);

  if (reward_exp) {
    int reward_sp = 0;
    int reward_sfp = 0;
    set_charac_party_bonus_exp(0);
    set_charac_member_bonus_exp(0);
    set_charac_fatigue_buf_bonus_exp(0);
    const bool level_up =
        gain_exp_sp(reward_exp, reward_sp, reward_sfp, static_cast<eExpAddReason>(13), 0, false);
    if (level_up) {
      if (getCurCharacStamina() <= 99u) {
        setCurCharacStamina(100u);
      }
      if (get_state() == 3) {
        SendNotiPacket(static_cast<eSendTarget>(0), static_cast<ENUM_NOTIPACKET>(2), 0);
        SendNotiPacket(static_cast<eSendTarget>(1), static_cast<ENUM_NOTIPACKET>(2), 1);
      } else if (get_state() > 4) {
        SendNotiPacket(static_cast<eSendTarget>(2), static_cast<ENUM_NOTIPACKET>(2), 1);
      }
    }
    if (get_state() == 3) {
      SendNotiPacket(static_cast<eSendTarget>(1), static_cast<ENUM_NOTIPACKET>(37), 0);
      if (level_up) {
        decide_growth_power_reward_system();
      }
    }
  }

  if (quest->reward_type == 0) {
    for (std::vector<std::pair<int, int>>::const_iterator it = reward_items.begin();
         it != reward_items.end();
         ++it) {
      if (it->first != 0) {
        SendAradEventItemLog(static_cast<unsigned long>(it->first), it->second);
      }
    }
    eventDeliveryQuestClear(
        quest_index, trigger_value, reward_items, reward_exp, reward_gold, reward_quest_point);
  }

  if (quest->reward_type == 1 || quest->reward_type == 2) {
    set_grow_type(planned_first_grow_type,
                  planned_second_grow_type,
                  0,
                  static_cast<eChangeGrowTypeReason>(0));

    PacketGuard basic_info;
    basic_info.put_header(0, 2);
    basic_info.put_byte(0);
    basic_info.put_short(1);
    make_basic_info(basic_info, 0);
    basic_info.finalize(true);
    G_GameWorld()->send_all(basic_info, this);

    if (quest->reward_type == 1) {
      CStreamGuard guard(GlobalData::s_stream_pool->Acquire("user.cpp", 23277), true);
      guard << 36;
      guard << GetUID();
      SIG_LOAD_SKILL* const skill = guard.GetInBuffer<SIG_LOAD_SKILL>();
      std::memset(skill, 0, sizeof(*skill));
      skill->charac_no = static_cast<unsigned int>(getCurCharacNo());
      skill->skill_table_index = 1;
      skill->script_version = G_CDataManager()->get_pvp_skill_tree_parameter_script()->version;
      GlobalData::s_msgq_mgr->put(MsgQueueMgr::DB_Q, guard);
    }
  }

  if (quest->reward_type == 20) {
    APSystem::CUserProc::ClearActionAndSendtoUser(
        this, static_cast<APSystem::_ActionGroupIndex>(0), 0, static_cast<ENUM_PACKETCLASS>(0));
    LogHistory("ExpertJob+,%d,%d", get_charac_level(), quest->value_c0);
    if (expert_job_script) {
      static_cast<expert_job::CCharacExpertJob*>(
          GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)))
          ->InitScript(expert_job_script);
    }
    PacketGuard basic_info;
    basic_info.put_header(0, 2);
    basic_info.put_byte(0);
    basic_info.put_short(1);
    make_basic_info(basic_info, 0);
    basic_info.finalize(true);
    G_GameWorld()->send_all(basic_info, this);
  }

  if (quest->reward_type == 21) {
    AddDungeonClear(quest->value_c0, 3);
    PacketGuard dungeon_packet;
    const client_basic_notification_protocol::DungeonPermissionEntry entry = {
        static_cast<uint16_t>(quest->value_c0), 4u};
    if (client_basic_notification_protocol::BuildDungeonPermissionNotification(
            *dungeon_packet.get(), &entry, 1u)) {
      Send(dungeon_packet);
    }
  }

  const int response_sent = Send(response);
  if (response_sent == 1 && special_quest_status::HasReward(quest_index)) {
    // The reward response may apply a client-side temporary increment.
    // Follow it with the native completed-reward list, never precede it.
    special_quest_status::RefreshCompletedRewardQuestInfo(this);
  }
  if (response_sent == 1 && (quest->reward_type == 1 || quest->reward_type == 2)) {
    // The client must commit the grow-type quest response before it sees
    // the new lucky-character roster and refreshed +1 skill projection.
    lucky_character::RefreshSkills(this);
  }
  if (equipment_changed) {
    send_equip(oldsrv::config::kEquipmentTypeCreature);
  }
  if (inserted_money < requested_money) {
    SendMoneyFullReason(static_cast<ENUM_MONEY_FULL_REASON>(4), requested_money, inserted_money);
  }
  return 0;
}


