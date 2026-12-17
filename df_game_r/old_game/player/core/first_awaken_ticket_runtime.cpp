#include "old_game/player/core/first_awaken_ticket_runtime.h"

#include <set>
#include <cstring>
#include <utility>
#include <vector>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/n_quest/datamanager/skill_quest_runtime.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/player/core/character_growth_tables.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/account_quest_owner.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "old_game/progression/skill/skill_runtime.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

namespace first_awaken_ticket {
namespace {

const unsigned int kAction = 116u;
const unsigned int kMaximumDepth = 64u;


bool MatchesFirstAwakening(const Quest& quest, int job, int grow) {
  return quest.quest_index > 0 && quest.quest_index < 30000 && quest.check_grow_type_mode == 2 &&
         !quest.account_quest && !quest.event && quest.minimum_level <= 50 &&
         quest.checkPossibleJob(static_cast<ENUM_CHARACTERJOB>(job)) == 1 &&
         quest.checkMatchedGrowType(static_cast<ENUM_CHARACTERJOB>(job), grow, 0) == 1;
}


bool CollectChain(CDataManager& data,
                  const UserQuest& state,
                  int id,
                  int job,
                  int grow,
                  unsigned int depth,
                  std::set<int>& visiting,
                  std::set<int>& completed,
                  std::vector<int>& plan) {
  if (id <= 0 || id >= 30000 || depth > kMaximumDepth)
    return false;
  if (state.isClearQuest(id) == 1 || completed.count(id))
    return true;
  if (!visiting.insert(id).second)
    return false;
  Quest* const quest = data.find_quest(id);
  if (!quest || !MatchesFirstAwakening(*quest, job, grow) ||
      (quest->reward_type != 0 && (quest->reward_type != 2 || quest->value_c0 != 1)))
    return false;
  // A coupon cannot choose a mutually exclusive unselected quest branch.
  // The current first-awakening chains have one prerequisite per step.
  if (!quest->condition_values.empty() || quest->conditions.size() > 1u)
    return false;
  if (!quest->conditions.empty()) {
    const std::vector<int>& needs = quest->conditions.front();
    if (needs.size() != 1u ||
        !CollectChain(data, state, needs.front(), job, grow, depth + 1u, visiting, completed, plan))
      return false;
  }
  visiting.erase(id);
  completed.insert(id);
  plan.push_back(id);
  return true;
}


bool PreparePlan(CUser& user, std::vector<int>& plan) {
  CDataManager* const data = G_CDataManager();
  UserQuest* const state = user.getCurCharacQuestR();
  QuestList* const list = data ? data->get_quest_list() : 0;
  if (!state || !list || !list->getQuestList())
    return false;
  const int job = user.get_charac_job();
  const int grow = user.getCurCharFirstGrowType();
  const __gnu_cxx::hash_map<int, Quest*>& quests = *list->getQuestList();
  std::set<int> visiting;
  std::set<int> completed;
  bool found = false;
  for (__gnu_cxx::hash_map<int, Quest*>::const_iterator it = quests.begin(); it != quests.end();
       ++it) {
    Quest* const quest = it->second;
    if (!quest || it->first != quest->quest_index || quest->reward_type != 2 ||
        quest->value_c0 != 1 || !MatchesFirstAwakening(*quest, job, grow))
      continue;
    found = true;
    if (!CollectChain(*data, *state, it->first, job, grow, 0u, visiting, completed, plan))
      return false;
  }
  if (!found || plan.empty())
    return false;
  WongWork::CQuestClear projected = state->clear_quest;
  for (std::vector<int>::const_iterator it = plan.begin(); it != plan.end(); ++it) {
    if (!projected.setClearedQuest(static_cast<unsigned int>(*it)))
      return false;
  }
  return true;
}


} // namespace


int Use(CUser* user, int slot, int item_space, CStackableItem* item) {
  if (!user || !item || user->get_state() != 3 || !user->getCurCharacR() || item_space != 0 ||
      user->CheckInTrade() || user->isLocked4DataLoad() ||
      private_store::GetInstancePrivateStoreMgr()->IsBusyPrivateStore(user))
    return 19;
  if (!user->verifyStackableItemProcess(static_cast<StackableAction::Type>(kAction), item))
    return 23;
  const int job = user->get_charac_job();
  const int grow = user->getCurCharFirstGrowType();
  if (user->get_charac_level() < 50 || grow < 1 || grow > 4 ||
      user->getCurCharSecondGrowType() != 0 || job < 0 || job >= oldsrv::config::kCharacterJobCount)
    return 19;
  if (!item->usable_job_flags_[job] || user->get_charac_level() < item->getUsableLevel())
    return 23;
  if (account_quest::AccountQuestOwner::Instance().HasPendingMutation(user))
    return 19;
  CDataManager* const data = G_CDataManager();
  CCharacList* const characters = data ? data->get_character_list() : 0;
  std::vector<std::pair<int, int>> skills;
  if (!characters || !characters->characters_[job].is_valid_first_grow_type(grow) ||
      characters->characters_[job].get_give_skill(grow, 1, skills, 2u) != 1)
    return 19;
  // set_grow_type ignores a negative growtype_skill return. Preflight the
  // same normalized gifts against an isolated copy of both ordinary trees
  // so a missing prototype or full skill group cannot consume a coupon.
  NormalizeAutomaticGiveSkillLevels(user, job, grow, 1, skills);
  const SkillSlot* const current_skills = user->getCurCharacSkillR();
  if (!current_skills)
    return 19;
  SkillSlot projected_skills(*current_skills);
  for (std::vector<std::pair<int, int>>::const_iterator skill = skills.begin();
       skill != skills.end();
       ++skill) {
    if (skill->first < 1 || skill->first > 255 || skill->second < 0 || skill->second > 127)
      return 19;
    for (int tree = 0; tree < 2; ++tree) {
      const int projected = projected_skills.project_growtype_skill(
          job, skill->first, skill->second, static_cast<ENUM_SKILL_TREE_KIND>(tree));
      if (skill->second > 0 && projected < 0)
        return 19;
    }
  }
  CInventory* const inventory = user->getCurCharacInvenW();
  if (!inventory || inventory->CheckValidSlot(1, slot) != 1 ||
      user->CheckItemLock(static_cast<INVEN_TYPE>(1), slot))
    return 17;
  const Inven_Item* const source_record = inventory->GetInvenRef(1, slot);
  if (!source_record)
    return 17;
  Inven_Item record;
  std::memcpy(&record, source_record, sizeof(record));
  if (record.getKey() != static_cast<unsigned int>(item->get_index()) || record.get_add_info() < 1)
    return 17;
  const int usable = inventory->try_use_item(slot, 1, item_space);
  if (usable != 0)
    return usable;
  std::vector<int> plan;
  if (!PreparePlan(*user, plan))
    return 19;

  // Nothing after this point consults client-selected job/quest IDs. Both
  // the stage transition and the cleared bits are from the loaded PVF.
  const int consume = inventory->use_item(slot, 1, item_space);
  if (consume != 0)
    return consume;
  user->set_grow_type(
      static_cast<unsigned char>(grow), 1u, 0, static_cast<eChangeGrowTypeReason>(0));
  if (user->getCurCharFirstGrowType() != grow || user->getCurCharSecondGrowType() != 1) {
    // The void legacy ABI can reject before changing the stage. Restore the
    // exact consumed stack and leave the task chain untouched in that case.
    // GetInvenSlot and Inven_Item's retail value copy omit the opaque GUID.
    // Restore through the bound slot so compensation retains every byte.
    Inven_Item* const restore = inventory->GetInvenRef(1, slot);
    if (restore)
      std::memcpy(restore, &record, sizeof(record));
    return 19;
  }
  UserQuest* const state = user->getCurCharacQuestW();
  for (std::vector<int>::const_iterator it = plan.begin(); it != plan.end(); ++it) {
    state->clear_quest.setClearedQuest(static_cast<unsigned int>(*it));
    for (unsigned int active = 0; active < 20u; ++active) {
      if (state->play_quest[active] == static_cast<unsigned int>(*it)) {
        state->play_quest[active] = 0;
        state->play_quest_trigger[active] = 0;
      }
    }
  }
  user->_processContinuousItem(record.getKey(), item);
  return 0;
}


void Synchronize(CUser* user, int slot, int item_space) {
  if (!user || !user->getCurCharacR())
    return;
  user->SendNotiPacket(static_cast<CUser::eSendTarget>(1), ENUM_NOTIPACKET_USERINFO, 1);
  user->send_skill_info();
  user->send_clear_quest_list();
  PacketGuard info;
  if (user->getCurCharacQuestR()->get_quest_info(reinterpret_cast<char*>(&info)))
    user->Send(info);
  user->SendUpdateItemList(
      static_cast<CUser::eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(item_space), slot);
}


} // namespace first_awaken_ticket
