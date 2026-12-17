#include "event11_runtime_bridge.h"
#include "old_game/appearance/avatar/dream_avatar_bind_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/economy/mall/cn_devil_contract_runtime.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/packet_dispatcher_disguise_request.h"
#include "old_game/world/region/village_object_scale_dispatchers.h"
#include "common/config.h"
#include "old_game/progression/quest/quest_state_runtime.h"
#include "old_game/dungeon/instance/dungeon_pvp_value_types.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/appearance/knight_shield/knight_shield_runtime.h"
#include "old_game/pvp/battlefield/battle_field.h"
#include "common/manager/user.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"
#include "old_game/player/core/cuser.h"

#include <cstring>
#include <list>

// IDA_EA: 0x865851C
// IDA_NAME: _ZN5CUser14ResetCurCharacEv
// DEMANGLED: CUser::ResetCurCharac(void)


void* CUser::ResetCurCharac() {
  CUser* const user = this;
  if (!tower_quickslot::RestoreBeforeCharacterChange(user)) {
    return 0;
  }
  gm_web_job::ResetLiveSidecar(user);
  disguise_request_state::Clear(user);
  village_object_scale::ClearScaleEffect(user);
  // Snapshot-bound cleanup must run before setCurCharac(0); removing the
  // pending token also makes every later DB reply unable to republish.
  knight_shield::EndDeckSession(user);
  // Drop only the session-local continuation.  State-0/1/2 DB intent remains
  // durable and is recovered or finalized by the next character preflight.
  expert_job_giveup::ClearLiveSidecar(user);
  increase_chance_lottery::ClearLiveSidecar(user);
  raid_inventory_reward::ClearLiveSidecar(user);
  cn_rental::ClearLiveSidecar(user);
  carry_gold::ClearLiveSidecar(user);
  creature_growth::ClearLiveSidecar(user);
  cn12_event11_bridge::OnDisconnect(user);
  // Resolve any deferred exit obligation while the old selected character
  // still exists; then cancel/refund its exact counted-service requests.
  cn_devil_contract::EndSession(user);
  dream_avatar_bind::EndSession(user);

  user->getPVPResultRefW()->Clear();
  user->getBattleRecordRefW()->clear();
  reset_list_.clear();
  user->getDungeonClearRefW()->clear();

  user->gm_boss_tower_stage_override_ = 0;
  user->gm_boss_tower_map_index_override_ = 0;

  if (user->getCurCharacR()) {
    CInventory* inventory = user->getCurCharacInvenR();
    reinterpret_cast<WongWork::CAvatarItemMgr*>(inventory->GetAvatarItemMgrW())->Reset();
    user->getCurCharacSkillR()->clear_all_skills_both();
    user->getCurCharacCargoR()->reset();
    user->getCurCharacQuestR()->reset();
    user_creature::CCreatureMgr* const creature_mgr =
        reinterpret_cast<user_creature::CCreatureMgr*>(inventory->GetCreatureMgrW());
    creature_mgr->Reset();
    creature_mgr->SetUser(user);
    if (static_cast<unsigned char>(user->isDisguiseCharac())) {
      user->setDisguiseCharac(false, 0, 0);
    }
  }

  user->reset_guild_temp_exp();
  user->reset_guild_exp();
  user->reset_level_before_dungeon();
  for (unsigned int member_count = 1; member_count <= 4; ++member_count) {
    const unsigned int charac_no = static_cast<unsigned int>(user->getCurCharacNo());
    WongWork::CDeathTowerRanking* table = WongWork::CDeathTowerRanking::getRankTable(member_count);
    table->unregistBestRecord(charac_no);
    WongWork::CDeathTowerRanking::getRankTable(member_count)
        ->unregistRanking(static_cast<unsigned int>(user->getCurCharacNo()));
  }
  user->resetCurCharacSchoolPoint();

  if (user->getCurCharacR()) {
    const int charac_job = user->get_charac_job();
    GameWorld* const world = G_GameWorld();
    if (world && charac_job >= 0 && charac_job < oldsrv::config::kCharacterJobCount) {
      --world->occupation_counts_[charac_job];
    }
  }

  user->setCurCharac(0);
  dream_avatar_bind::ReleaseAfterInventoryUnbound(user);
  user->setTagCharac(0);
  party_index_ = -1;
  trade_space_index_ = -1;
  pvp_index_ = -1;
  war_room_index_ = -1;
  blue_marble_index_ = -1;
  move_space_ = 0;
  game_master_mode_ = 0;
  network_lifecycle_state_.mercenary_reward_dice_override = 0;
  network_lifecycle_state_.mercenary_selection_index = -1;
  ting_flag_ = 0;
  playing_dungeon_index_ = -1;
  program_logout_ = 0;
  quest_reward_request_count_ = 0;
  quest_reward_request_tick_ = 0;

  WongWork::CMailBox* mailbox = user->GetMailBox();
  if (mailbox) {
    mailbox->Init();
  }

  user->set_guildwar_point_per_pvpplay(0);
  std::memset(&guild_info_, 0, sizeof(guild_info_));
  guild_agit_info_.enabled_ = 0;
  user->resetGuildCreateFlag();
  user->resetTempGuildNameAddr();
  user->reset_pvp_masterid_walkingout_me();
  mcap_manager_.resetExposedCount();
  revival_time_ = 0;
  use_apc_potion_time_ = 0;
  village_attacked_reward_ = 0;
  pc_room_auth_ = 0;
  std::memset(&exp_reward_, 0, 4u);
  user->setForceDropFlag(false);
  save_rental_info_to_exchange_ = 1;
  load_rental_info_from_exchange_ = 0;
  combo_skill_set_ = 0;
  return user;
}


