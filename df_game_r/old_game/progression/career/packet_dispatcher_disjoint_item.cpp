#include "old_game/progression/career/packet_dispatcher_disjoint_item.h"

#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "old_game/progression/career/disjoint_abi.h"
#include "old_game/progression/career/disjoint_machine_protocol.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/history_log_abi.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/statistics_runtime.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item_space_runtime.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/progression/career/expert_job_disjointer.h"
#include "old_game/progression/career/character_expert_job.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/progression/quest/quest_skill_expert_job.h"
#include "old_game/progression/quest/quest_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/secu_protection_field_abi.h"
#include "infra/security/policy/service_restrict_manager_abi.h"

#include <vector>

enum ENUM_ERROR : int {};

namespace {

void SendDisjointError(CUser* user, int command, int error) {
    if (user) {
        user->SendCmdErrorPacket(static_cast<ENUM_CMDPACKET>(command),
                                 static_cast<unsigned char>(error));
    }
}

// IDA_EA: 0x81F8A7C
// IDA_NAME: _Z30_check_disjointable_user_stateP5CUser14ENUM_CMDPACKETcs
bool CheckDisjointableUserState(CUser* user,
                                int command,
                                int item_space,
                                int item_slot) {
    if (!user || user->get_state() <= 2) {
        return false;
    }

    ServiceRestrictManager* const restrict_manager =
        ARAD::Singleton<ServiceRestrictManager>::Get();
    if (restrict_manager && restrict_manager->isRestricted(
                                user, RestrictCategory::AuthMobile, 10)) {
        SendDisjointError(user, command, 209);
        return false;
    }

    CSecu_ProtectionField* const protection =
        GlobalData::s_pSecuProtectionField;
    if (protection) {
        const char wire_space = static_cast<char>(item_space);
        const short wire_slot = static_cast<short>(item_slot);
        const int error = protection->CheckItemRarity(
            user,
            static_cast<SECURITY_PROTCTION>(40),
            protection->GetItemPtr(user, wire_space, wire_slot),
            protection->GetInvenItemPtr(user, wire_space, wire_slot));
        if (error) {
            SendDisjointError(user, command, error);
            return false;
        }
    }
    return true;
}

// IDA_EA: 0x81F8FE3 (NPC branch reached through GetPredictDisjointItems)
// IDA_NAME: _Z25_check_disjoint_need_slotP5CUserP5CItemR10Inven_ItemPN10expert_job11CDisjointerE
bool CheckNpcDisjointOutputCapacity(CUser* user, CItem* source_item) {
    if (!user || !source_item) {
        return false;
    }
    DisJoint* const disjoint = G_CDataManager()->get_disjoint();
    std::vector<int32_t>* const predicted =
        disjoint ? disjoint->GetPredictResult(source_item->get_rarity()) : 0;
    const CInventory* const inventory = user->getCurCharacInvenR();
    if (!predicted || !inventory) {
        return false;
    }

    // ELF _check_disjoint_need_slot @0x81F8FE3 keeps three eleven-entry
    // tables: required item-type slots, outputs which can reuse an existing
    // stack, and current empty slots.  Type 0 is the common/fallback space.
    int required[11] = {0};
    int reusable_stacks[11] = {0};
    int empty_slots[11] = {0};
    for (std::vector<int32_t>::const_iterator it = predicted->begin();
         it != predicted->end(); ++it) {
        if (*it == 0) {
            continue;
        }
        CItem* const output_data = G_CDataManager()->find_item(*it);
        if (!output_data || !output_data->vtable_ ||
            !output_data->vtable_->make_item) {
            continue;
        }

        Inven_Item output;
        output.item_id_ = *it;
        output.set_add_info(1);
        output_data->vtable_->make_item(output_data, output);
        const int item_type = static_cast<int>(output.item_category_);
        if (item_type < 0 || item_type > 10) {
            return false;
        }

        int reusable_type = 11;
        if (inventory->IsExistStackable(
                *it, static_cast<Inven_Item::ITEM_TYPE>(item_type))) {
            reusable_type = item_type;
        } else if (inventory->IsExistStackable(
                       *it, static_cast<Inven_Item::ITEM_TYPE>(0))) {
            reusable_type = 0;
        }
        if (reusable_type != 11) {
            ++reusable_stacks[reusable_type];
            ++required[reusable_type];
        } else {
            ++required[item_type];
        }
    }

    for (int item_type = 0; item_type <= 10; ++item_type) {
        empty_slots[item_type] = inventory->InvenEmptycount(
            static_cast<Inven_Item::ITEM_TYPE>(item_type));
    }
    int fallback_slots_needed = 0;
    for (int item_type = 0; item_type <= 10; ++item_type) {
        const int local_capacity =
            empty_slots[item_type] + reusable_stacks[item_type];
        if (local_capacity < required[item_type]) {
            fallback_slots_needed += required[item_type] - local_capacity;
        }
    }
    return empty_slots[0] >= fallback_slots_needed;
}

// IDA_EA: 0x81F8BA1 (portable-material branch)
// IDA_NAME: _Z30_check_disjointable_item_stateP5CUseriiR10Inven_ItemPP5CItemS0_t
int CheckPortableDisjointMaterial(CInventory* inventory,
                                  uint16_t material_slot,
                                  CItem* source_data) {
    if (material_slot == 0xffffu) {
        return 0;
    }
    const Inven_Item* const material = inventory
        ? inventory->GetInvenRef(1, static_cast<int>(material_slot))
        : 0;
    if (!material || material->item_id_ == 0 || material->get_add_info() < 1) {
        return 22;
    }
    CItem* const material_data =
        G_CDataManager()->find_item(material->item_id_);
    if (!material_data || material_data->is_stackable() != 1) {
        return 21;
    }
    const int portable_index =
        static_cast<CStackableItem*>(material_data)
            ->private_store_info_.expert_job_value_1;
    if (portable_index == -1) {
        return 1;
    }
    STExpertJobScript* const script = expert_job::CDisjointer::GetScript();
    const int maximum_level =
        script ? script->GetPortableDisjointPossibleLevel(portable_index) : -1;
    if (maximum_level == -1) {
        return 1;
    }
    if (!source_data) {
        return 17;
    }
    const int source_level = source_data->getUsableLevel() != 0
                                 ? source_data->getUsableLevel()
                                 : source_data->get_grade();
    return source_level > maximum_level ? 13 : 0;
}

bool StageDisjointItemDeletion(
    CInventory& desired_inventory,
    INVEN_TYPE inventory_type,
    int slot,
    int count,
    eItemDelReason reason,
    lottery_transaction::InventoryEffectJournal& effect_journal) {
    if ((inventory_type != static_cast<INVEN_TYPE>(0) &&
         inventory_type != static_cast<INVEN_TYPE>(1)) ||
        count <= 0 ||
        desired_inventory.CheckValidSlot(inventory_type, slot) != 1) {
        return false;
    }

    Inven_Item* const target = desired_inventory.GetInvenRef(
        static_cast<int>(inventory_type), slot);
    if (!target || target->item_id_ == 0) {
        return false;
    }

    const Inven_Item before = *target;
    int remaining_count = 0;
    int deleted_count = 1;
    if (inventory_type == static_cast<INVEN_TYPE>(0) ||
        before.item_category_ == 1) {
        if (count != 1) return false;
        target->reset();
    } else {
        const int before_count = before.get_add_info();
        if (before_count < count) return false;
        deleted_count = count;
        remaining_count = before_count - count;
        if (remaining_count == 0) {
            target->reset();
        } else {
            target->set_add_info(remaining_count);
        }
    }

    effect_journal.RecordItemDelete(static_cast<int>(inventory_type),
                                    remaining_count,
                                    deleted_count,
                                    before,
                                    static_cast<int>(reason));
    if (remaining_count == 0) {
        if (reason == static_cast<eItemDelReason>(13)) {
            effect_journal.RecordUpgradeDisjoint(
                static_cast<unsigned int>(before.item_id_),
                static_cast<unsigned int>(before.GetUpgrade()));
        }
        effect_journal.RecordEventWeaponRemoved(
            static_cast<unsigned int>(before.item_id_));
    }
    return true;
}

}  // namespace

// IDA_EA: 0x859567C
// IDA_NAME: _ZN23DisPatcher_DisJointItemC2Ev
// DEMANGLED: DisPatcher_DisJointItem::DisPatcher_DisJointItem(void)
DisPatcher_DisJointItem::DisPatcher_DisJointItem()
    : IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)>() {}

// IDA_EA: 0x82333B0
// IDA_NAME: _ZN23DisPatcher_DisJointItemD2Ev
// DEMANGLED: DisPatcher_DisJointItem::~DisPatcher_DisJointItem()
// IDA_EA: 0x82333E0
// IDA_NAME: _ZN23DisPatcher_DisJointItemD0Ev
// DEMANGLED: DisPatcher_DisJointItem::~DisPatcher_DisJointItem()
DisPatcher_DisJointItem::~DisPatcher_DisJointItem() {}

// IDA_EA: 0x81FA0F6
// IDA_NAME: _ZN23DisPatcher_DisJointItem22_checkDisjointableItemERK10Inven_ItemP5CUser
// DEMANGLED: DisPatcher_DisJointItem::_checkDisjointableItem(Inven_Item const&,CUser *)
int DisPatcher_DisJointItem::check_disjointable_item(
    const Inven_Item& inventory_item,
    CUser* machine_owner,
    CItem*& item_data) {
    if (inventory_item.amplify_option_.isIdentified() != 1 &&
        !machine_owner) {
        return 174;
    }

    item_data = G_CDataManager()->find_item(inventory_item.item_id_);
    if (!item_data) return 17;
    if (item_data->vtable_ && item_data->vtable_->is_impossible_disjoint &&
        item_data->vtable_->is_impossible_disjoint(item_data)) {
        return 19;
    }
    return item_data->GetAttachType() == 2 ? 17 : 0;
}

// IDA_EA: 0x81F92CA
// IDA_NAME: _ZN23DisPatcher_DisJointItem9_disjointEP5CUserii14ENUM_CMDPACKETS1_t
// DEMANGLED: DisPatcher_DisJointItem::_disjoint(CUser *,int,int,ENUM_CMDPACKET,CUser *,unsigned short)


int DisPatcher_DisJointItem::_disjoint(CUser* user,
                                       int item_slot,
                                       int item_space,
                                       int command,
                                       CUser* machine_owner,
                                       uint16_t material_slot) {
  tower_quickslot::ScopedInsertContext tower_insert_context(user);
  // ELF symbol _check_disjointable_user_state @0x81F8A7C owns the mobile
  // restriction and item-rarity protection gates before any mutation.
  if (!user || !user->getCurCharacR() || user->CheckInTrade() ||
      !CheckDisjointableUserState(user, command, item_space, item_slot)) {
    return 0;
  }
  if (!G_CDataManager() || !G_Store()) {
    SendDisjointError(user, command, 17);
    return 0;
  }

  const int inventory_type = GetInvenTypeFromItemSpace(static_cast<ENUM_ITEMSPACE>(item_space));

  expert_job::CDisjointer* disjointer = 0;
  if (machine_owner) {
    expert_job::CExpertJob* const expert = machine_owner->GetCurCharacExpertJob();
    if (!expert || expert->GetType() != 3) {
      SendDisjointError(user, command, 19);
      return 0;
    }
    disjointer = static_cast<expert_job::CDisjointer*>(expert);
    if (!disjointer->isMine(machine_owner)) {
      SendDisjointError(user, command, 19);
      return 0;
    }
    const int fee = disjointer->get_disjoint_cost();
    if (fee < 0 || (machine_owner != user && user->getCurCharacMoney() < fee)) {
      SendDisjointError(user, command, 21);
      return 0;
    }
    if (!machine_owner->CheckMoney(fee)) {
      SendDisjointError(user, command, 10);
      return 0;
    }
    expert_job::CCharacExpertJob* const owner_state = static_cast<expert_job::CCharacExpertJob*>(
        machine_owner->GetCharacExpandData(static_cast<ENUM_CHARAC_EXPAND_TYPE>(0)));
    if (!owner_state || owner_state->get_disjoint_machine_endurance() <= 0) {
      SendDisjointError(user, command, 189);
      return 0;
    }
  }

  if (user->CheckItemLock(inventory_type, item_slot)) {
    SendDisjointError(user, command, 213);
    return 0;
  }

  CInventory* const inventory = user->getCurCharacInvenW();
  if (!inventory) {
    SendDisjointError(user, command, 17);
    return 0;
  }
  Inven_Item* const source_ref = inventory->GetInvenRef(inventory_type, item_slot);
  if (!source_ref || source_ref->item_id_ == 0 || source_ref->item_category_ == 5 ||
      !source_ref->isEquipableItemType()) {
    SendDisjointError(user, command, 17);
    return 0;
  }
  Inven_Item source = *source_ref;

  GameWorld* const world = G_GameWorld();
  if (material_slot != 0xffffu && (!world || world->IsPVPChannel())) {
    SendDisjointError(user, command, 96);
    return 0;
  }

  CItem* source_data = 0;
  const int source_error = check_disjointable_item(source, machine_owner, source_data);
  if (source_error != 0) {
    SendDisjointError(user, command, source_error);
    return 0;
  }

  const int material_error = CheckPortableDisjointMaterial(inventory, material_slot, source_data);
  if (material_error) {
    SendDisjointError(user, command, material_error);
    return 0;
  }

  if (!disjointer && !CheckNpcDisjointOutputCapacity(user, source_data)) {
    SendDisjointError(user, command, 4);
    return 0;
  }

  DisJointResult result;
  DisJoint* const npc_disjoint = G_CDataManager()->get_disjoint();
  if (!disjointer && !npc_disjoint) {
    SendDisjointError(user, command, 17);
    return 0;
  }
  const int result_error = disjointer
                               ? disjointer->get_disjoint_result(source_data, &source, result, user)
                               : npc_disjoint->GetResult(source.item_id_, result);
  if (result_error > 0) {
    SendDisjointError(user, command, result_error);
    return 0;
  }

  // Allocate every packet buffer before creating a detached resource plan.
  // No live inventory, money, endurance, statistics, log, or notification
  // changes occur until both packet branches and both journals are ready.
  PacketGuard response;
  PacketGuard owner_notification;
  if (!response.get() || (disjointer && machine_owner != user && !owner_notification.get())) {
    return 0;
  }

  CItem* output_data[5] = {0, 0, 0, 0, 0};
  Inven_Item output_items[5];
  int output_sell_prices[5] = {0, 0, 0, 0, 0};
  for (int index = 0; index <= 4; ++index) {
    if (result.values[index + 5] == 0)
      continue;
    output_data[index] = G_CDataManager()->find_item(result.values[index + 5]);
    if (!output_data[index] || !output_data[index]->vtable_ ||
        !output_data[index]->vtable_->make_item || result.values[index] <= 0) {
      SendDisjointError(user, command, 17);
      return 0;
    }

    output_items[index].item_id_ = result.values[index + 5];
    output_items[index].set_add_info(result.values[index]);
    output_data[index]->vtable_->make_item(output_data[index], output_items[index]);
    G_Store()->GetSellItemPrice(output_items[index],
                                output_data[index],
                                static_cast<short>(output_items[index].get_add_info()),
                                false,
                                output_sell_prices[index]);
  }

  InventoryMemory requester_snapshot_memory;
  InventoryMemory requester_desired_memory;
  CInventory requester_snapshot;
  CInventory requester_desired;
  requester_snapshot.SetInventoryMemory(&requester_snapshot_memory);
  requester_desired.SetInventoryMemory(&requester_desired_memory);
  if (!requester_snapshot.copy_transaction_state(*inventory) ||
      !requester_desired.copy_transaction_state(requester_snapshot)) {
    SendDisjointError(user, command, 4);
    return 0;
  }
  requester_desired.detach_transaction_observers();

  lottery_transaction::InventoryEffectJournal requester_effects;
  try {
    if (material_slot != 0xffffu && !StageDisjointItemDeletion(requester_desired,
                                                               static_cast<INVEN_TYPE>(1),
                                                               static_cast<int>(material_slot),
                                                               1,
                                                               static_cast<eItemDelReason>(3),
                                                               requester_effects)) {
      SendDisjointError(user, command, 22);
      return 0;
    }
    if (!StageDisjointItemDeletion(requester_desired,
                                   static_cast<INVEN_TYPE>(inventory_type),
                                   item_slot,
                                   1,
                                   static_cast<eItemDelReason>(9),
                                   requester_effects)) {
      SendDisjointError(user, command, 17);
      return 0;
    }
  } catch (...) {
    return 0;
  }

  expert_job::disjoint_protocol::DisjointItemResultEntry response_entries[5];
  int output_indexes[5] = {-1, -1, -1, -1, -1};
  size_t output_count = 0u;
  try {
    for (int index = 0; index <= 4; ++index) {
      if (!output_data[index])
        continue;
      const int inserted_slot =
          lottery_transaction::PreviewInsertInventoryItem(requester_desired,
                                                          output_items[index],
                                                          static_cast<eItemAddReason>(10),
                                                          requester_effects);
      if (inserted_slot < 0 ||
          output_count >=
              static_cast<size_t>(expert_job::disjoint_protocol::kMaximumDisjointResultEntries)) {
        SendDisjointError(user, command, 4);
        return 0;
      }
      output_indexes[index] = inserted_slot;
      response_entries[output_count].inventory_slot = static_cast<int16_t>(inserted_slot);
      response_entries[output_count].item_id = output_items[index].item_id_;
      response_entries[output_count].item_count = output_items[index].get_add_info();
      ++output_count;
    }
  } catch (...) {
    return 0;
  }

  if (response.clear() == 0 || response.put_header(ENUM_PACKETCLASS_CMDPACKET, command) != 1 ||
      response.put_byte(1) != 1 || response.put_short(item_slot) != 1 ||
      response.put_byte(item_space) != 1 ||
      response.put_byte(static_cast<unsigned char>(output_count)) != 1) {
    return 0;
  }
  for (size_t index = 0u; index < output_count; ++index) {
    if (response.put_short(response_entries[index].inventory_slot) != 1 ||
        response.put_int(response_entries[index].item_id) != 1 ||
        response.put_int(response_entries[index].item_count) != 1) {
      return 0;
    }
  }

  expert_job::DisjointCompletionPlan completion_plan;
  if (disjointer) {
    PacketGuard* const owner_packet = machine_owner != user ? &owner_notification : 0;
    if (disjointer->prepare_disjoint_completion(user, response, owner_packet, completion_plan) !=
            1 ||
        completion_plan.requester != user || completion_plan.owner != machine_owner ||
        requester_snapshot.get_money() != completion_plan.requester_money_before) {
      return 0;
    }
    requester_desired.set_money(static_cast<unsigned int>(completion_plan.requester_money_after));
    if (!completion_plan.owner_request && completion_plan.fee > 0) {
      requester_effects.RecordMoneySubtract(
          static_cast<unsigned int>(completion_plan.requester_money_after),
          static_cast<unsigned int>(completion_plan.fee),
          static_cast<unsigned int>(completion_plan.fee),
          0x1d);
    }
  } else if (!expert_job::disjoint_protocol::FinalizePacket(response)) {
    return 0;
  }

  InventoryMemory owner_snapshot_memory;
  InventoryMemory owner_desired_memory;
  CInventory owner_snapshot;
  CInventory owner_desired;
  lottery_transaction::InventoryEffectJournal owner_effects;
  CInventory* owner_inventory = 0;
  if (disjointer && !completion_plan.owner_request) {
    owner_inventory = machine_owner->getCurCharacInvenW();
    owner_snapshot.SetInventoryMemory(&owner_snapshot_memory);
    owner_desired.SetInventoryMemory(&owner_desired_memory);
    if (!owner_inventory || !owner_snapshot.copy_transaction_state(*owner_inventory) ||
        !owner_desired.copy_transaction_state(owner_snapshot) ||
        owner_snapshot.get_money() != completion_plan.owner_money_before) {
      return 0;
    }
    owner_desired.detach_transaction_observers();
    owner_desired.set_money(static_cast<unsigned int>(completion_plan.owner_money_after));
    if (completion_plan.fee > 0) {
      owner_effects.RecordMoneyAdd(static_cast<unsigned int>(completion_plan.owner_money_after),
                                   static_cast<unsigned int>(completion_plan.fee),
                                   0x16);
    }
  }

  WongWork::CAvatarItemMgr requester_committed_avatar_token;
  WongWork::CAvatarItemMgr owner_committed_avatar_token;
  if (!requester_desired.prepare_avatar_transaction_token(requester_committed_avatar_token) ||
      (owner_inventory &&
       !owner_desired.prepare_avatar_transaction_token(owner_committed_avatar_token)) ||
      !requester_effects.Prepare(*user) ||
      (owner_inventory && !owner_effects.Prepare(*machine_owner))) {
    return 0;
  }

  WongWork::CAvatarItemMgr requester_replaced_avatar_manager;
  WongWork::CAvatarItemMgr owner_replaced_avatar_manager;
  if (!inventory->commit_prepared_transaction_state(requester_snapshot,
                                                    requester_desired,
                                                    requester_committed_avatar_token,
                                                    requester_replaced_avatar_manager)) {
    return 0;
  }
  if (owner_inventory &&
      !owner_inventory->commit_prepared_transaction_state(owner_snapshot,
                                                          owner_desired,
                                                          owner_committed_avatar_token,
                                                          owner_replaced_avatar_manager)) {
    inventory->rollback_prepared_transaction_state(requester_desired,
                                                   requester_snapshot,
                                                   requester_committed_avatar_token,
                                                   requester_replaced_avatar_manager);
    return 0;
  }
  if (disjointer &&
      disjointer->commit_disjoint_machine_state_after_inventory_transaction(completion_plan) != 1) {
    if (owner_inventory) {
      owner_inventory->rollback_prepared_transaction_state(owner_desired,
                                                           owner_snapshot,
                                                           owner_committed_avatar_token,
                                                           owner_replaced_avatar_manager);
    }
    inventory->rollback_prepared_transaction_state(requester_desired,
                                                   requester_snapshot,
                                                   requester_committed_avatar_token,
                                                   requester_replaced_avatar_manager);
    return 0;
  }

  requester_effects.Publish(*user);
  if (owner_inventory)
    owner_effects.Publish(*machine_owner);

  if (material_slot != 0xffffu) {
    user->SendUpdateItem(static_cast<CUser::eSendTarget>(1),
                         static_cast<ENUM_ITEMSPACE>(0),
                         static_cast<int>(material_slot));
  }

  int source_sell_price = 0;
  G_Store()->GetSellItemPrice(
      source, source_data, static_cast<short>(source.get_add_info()), false, source_sell_price);
  GetInstanceValueStatistic()->AddValueStatistic(
      static_cast<VALUE_STATISTIC_FIELD>(19), user, static_cast<unsigned int>(source_sell_price));
  for (int index = 0; index <= 4; ++index) {
    if (output_indexes[index] < 0)
      continue;
    GetInstanceCubeStatistic()->collectCubeStatistics(
        output_items[index].item_id_,
        output_items[index].get_add_info(),
        user,
        static_cast<CUBE_STATISTIC_FIELD>(machine_owner ? 2 : 0));
    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(8),
        user,
        static_cast<unsigned int>(output_sell_prices[index]));
  }

  // The raw call supplies the action-group argument through its former
  // register context.  Group 7 is the disjoint item action used by this
  // command family; the current AP provider intentionally has an empty body.
  APSystem::CUserProc::ClearActionAndSendtoUser(
      user, static_cast<APSystem::_ActionGroupIndex>(7), 0, ENUM_PACKETCLASS_NOTIPACKET);

  HistoryLog::WriteDisJoint(user->history_stream(), source.item_id_);
  user->Send(response);
  if (disjointer && !completion_plan.owner_request) {
    completion_plan.owner->Send(owner_notification);
  }
  if (disjointer && completion_plan.endurance_after <= 0) {
    disjointer->OnCloseMission(completion_plan.owner,
                               static_cast<expert_job::ENUM_CLOSE_MISSION_TYPE>(0));
  }
  return 0;
}


// IDA_EA: 0x81F9FB8
// IDA_NAME: _ZN23DisPatcher_DisJointItem12dispatch_sigEP5CUserR9PacketBuf
// DEMANGLED: DisPatcher_DisJointItem::dispatch_sig(CUser *,PacketBuf &)
int DisPatcher_DisJointItem::dispatch_sig(CUser* user, PacketBuf& packet) {
    if (!user || user->CheckInTrade()) return 0;

    short item_slot = 0;
    unsigned char item_space = 0;
    unsigned short material_slot = 0xffffu;
    unsigned int source_item_id = 0;
    if (packet.get_short(item_slot) != 1) {
        return LineFunc(35024,
                        "virtual int DisPatcher_DisJointItem::dispatch_sig(CUser*, PacketBuf&)",
                        0, 0);
    }
    if (packet.get_byte(item_space) != 1) {
        return LineFunc(35026,
                        "virtual int DisPatcher_DisJointItem::dispatch_sig(CUser*, PacketBuf&)",
                        0, 0);
    }
    if (packet.get_short(material_slot) != 1) {
        return LineFunc(35030,
                        "virtual int DisPatcher_DisJointItem::dispatch_sig(CUser*, PacketBuf&)",
                        0, 0);
    }
    // The target client appends the source item id after the three legacy
    // fields (writer 0x01074AC3, final write 0x01074B61).  Consume it so the
    // request boundary matches the target wire format.  Its authoritative
    // server-side anti-tamper/business use is not yet proven, so do not make
    // it a new rejection condition here.
    if (packet.get_int(source_item_id) != 1) {
        return LineFunc(35030,
                        "virtual int DisPatcher_DisJointItem::dispatch_sig(CUser*, PacketBuf&)",
                        0, 0);
    }
    (void)source_item_id;
    return _disjoint(user,
                     static_cast<int>(item_slot),
                     static_cast<int>(item_space),
                     ENUM_CMDPACKET_DISJOINT_ITEM,
                     0,
                     material_slot);
}

// The state-0 template never calls these overridden no-op members; they
// exist as the concrete vtable slots retained by the original class.
// IDA_EA: 0x823339C
// IDA_NAME: _ZN23DisPatcher_DisJointItem4readER9PacketBufR8MSG_BASE
// DEMANGLED: DisPatcher_DisJointItem::read(PacketBuf &,MSG_BASE &)
int DisPatcher_DisJointItem::read(PacketBuf&, MSG_BASE&) { return 0; }
// IDA_EA: 0x82333A6
// IDA_NAME: _ZN23DisPatcher_DisJointItem7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: DisPatcher_DisJointItem::process(CUser *,MSG_BASE &,ParamBase &)
int DisPatcher_DisJointItem::process(CUser*, MSG_BASE&, ParamBase&) { return 0; }
