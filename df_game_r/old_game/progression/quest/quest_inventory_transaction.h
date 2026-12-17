#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#ifndef OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_INVENTORY_TRANSACTION_H_
#define OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_INVENTORY_TRANSACTION_H_

#include <algorithm>
#include <cstring>
#include <new>
#include <stdint.h>
#include <vector>

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/os_api.h"
#include "common/manager/system_time.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/avatar_aura/avatar_item_payload.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/gen_unique_no.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/progression/career/monster_card_upgrade_state.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"

namespace quest_inventory_transaction {

// Quest item grants must be projected before CMD31/CMD34 is finalized.  The
// production insert_event_items path is not a preview API: avatar, creature,
// statistics, history and DB branches all reach the live CUser.  This owner
// keeps a complete byte-for-byte inventory image and journals every external
// effect so packet failure cannot partially publish a quest reward.
class QuestInventoryTransaction {
public:
    QuestInventoryTransaction()
        : user_(0), live_(0), initial_win_points_(0),
          projected_win_points_(0), begun_(false),
          prepared_(false), committed_(false), published_(false) {
        expected_.SetInventoryMemory(&expected_memory_);
        desired_.SetInventoryMemory(&desired_memory_);
    }

    ~QuestInventoryTransaction() {
        if (committed_ && !published_) {
            (void)Rollback();
        }
        ReleasePreparedEffects(!committed_ && !published_);
    }

    bool Begin(CUser& user) {
        if (begun_) {
            return false;
        }
        user_ = &user;
        live_ = user.getCurCharacInvenW();
        if (!live_ || !expected_.copy_transaction_state(*live_) ||
            !desired_.copy_transaction_state(expected_)) {
            user_ = 0;
            live_ = 0;
            return false;
        }
        desired_.set_parent(0);
        initial_win_points_ = user.GetWinPoint();
        projected_win_points_ = initial_win_points_;
        effect_journal_.Clear();
        begun_ = true;
        return true;
    }

    const CInventory& desired_inventory() const { return desired_; }

    int DeleteEventItems(
        const std::vector<std::pair<int, int> >& items,
        std::vector<int>& deleted_slots,
        bool& equipment_changed,
        eMoneySubReason money_reason,
        eItemDelReason item_reason) {
        if (!begun_ || prepared_) {
            return 0;
        }
        int deleted_count = 0;
        for (std::vector<std::pair<int, int> >::const_iterator requested =
                 items.begin();
             requested != items.end();
             ++requested) {
            const int item_id = requested->first;
            int remaining = requested->second;
            if (remaining <= 0) {
                return 0;
            }

            if (item_id == 0) {
                const unsigned int current_money = desired_.get_money();
                if (current_money < static_cast<unsigned int>(remaining)) {
                    return 0;
                }
                const unsigned int final_money =
                    current_money - static_cast<unsigned int>(remaining);
                desired_.set_money(final_money);
                effect_journal_.RecordMoneySubtract(
                    final_money,
                    static_cast<unsigned int>(remaining),
                    static_cast<unsigned int>(remaining),
                    static_cast<int>(money_reason));
                PushDeletedItem(deleted_slots, 0, 0, remaining);
                ++deleted_count;
                continue;
            }

            if (item_id == 2) {
                if (projected_win_points_ < remaining) {
                    return 0;
                }
                projected_win_points_ -= remaining;
                win_point_deletions_.push_back(remaining);
                PushDeletedItem(deleted_slots, 0, 2, remaining);
                ++deleted_count;
                continue;
            }

            const int item_type = desired_.GetItemType(item_id);
            if (!item_type) {
                return 0;
            }
            int start = 0;
            int end = 0;
            desired_.StartEndPos(
                static_cast<Inven_Item::ITEM_TYPE>(item_type), start, end);
            bool found = false;

            if (item_type == 1) {
                for (int slot = start; slot <= end && remaining > 0; ++slot) {
                    const Inven_Item* const item = desired_.GetInvenRef(1, slot);
                    if (item && item->item_id_ == item_id) {
                        const int deleted_value = item->get_add_info();
                        if (!DeleteInventoryItem(static_cast<INVEN_TYPE>(1),
                                                 slot,
                                                 1,
                                                 item_reason)) {
                            return 0;
                        }
                        PushDeletedItem(deleted_slots,
                                        0,
                                        slot,
                                        deleted_value);
                        ++deleted_count;
                        --remaining;
                    }
                }
                for (int slot = 3; slot <= 8 && remaining > 0; ++slot) {
                    const Inven_Item* const item = desired_.GetInvenRef(1, slot);
                    if (item && item->item_id_ == item_id) {
                        const int deleted_value = item->get_add_info();
                        if (!DeleteInventoryItem(static_cast<INVEN_TYPE>(1),
                                                 slot,
                                                 1,
                                                 item_reason)) {
                            return 0;
                        }
                        PushDeletedItem(deleted_slots,
                                        0,
                                        slot,
                                        deleted_value);
                        ++deleted_count;
                        --remaining;
                    }
                }
                for (int slot = 0;
                     slot <
                             oldsrv::config::kGenericMutableEquipmentSlotCount &&
                         remaining > 0;
                    ++slot) {
                    const Inven_Item* const item = desired_.GetInvenRef(0, slot);
                    if (item && item->item_id_ == item_id) {
                        const int deleted_value = item->get_add_info();
                        if (!DeleteInventoryItem(static_cast<INVEN_TYPE>(0),
                                                 slot,
                                                 1,
                                                 item_reason)) {
                            return 0;
                        }
                        if (slot <= 11) {
                            equipment_changed = true;
                        }
                        PushDeletedItem(deleted_slots,
                                        3,
                                        slot,
                                        deleted_value);
                        ++deleted_count;
                        --remaining;
                    }
                }
                found = remaining == 0;
            } else {
                for (int pass = 0; pass != 2 && !found; ++pass) {
                    const int first_slot = pass == 0 ? 3 : start;
                    const int last_slot = pass == 0 ? 8 : end;
                    for (int slot = first_slot; slot <= last_slot; ++slot) {
                        const Inven_Item* const item =
                            desired_.GetInvenRef(1, slot);
                        if (!item || item->item_id_ != item_id ||
                            item->get_add_info() < remaining) {
                            continue;
                        }
                        if (!DeleteInventoryItem(static_cast<INVEN_TYPE>(1),
                                                 slot,
                                                 remaining,
                                                 item_reason)) {
                            return 0;
                        }
                        PushDeletedItem(deleted_slots,
                                        0,
                                        slot,
                                        remaining);
                        ++deleted_count;
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                return 0;
            }
        }
        // One requested equipment id may consume several physical slots; the
        // wire count is the number of emitted slot rows, not the number of
        // request pairs.  Every pair has already proved `found` above.
        return deleted_count;
    }

    


int InsertEventItems(const std::vector<std::pair<int, int>>& items,
                     std::vector<int>& inserted_slots,
                     eMoneyAddReason money_reason,
                     eItemAddReason item_reason,
                     bool preserve_existing_stackable_count_delta = false) {
  if (!begun_ || prepared_) {
    return -1;
  }
  tower_quickslot::ScopedInsertContext tower_insert_context(user_);
  int inserted_count = 0;
  for (std::vector<std::pair<int, int>>::const_iterator requested = items.begin();
       requested != items.end();
       ++requested) {
    const int item_id = requested->first;
    const int requested_count = requested->second;
    if (requested_count < 0 && !preserve_existing_stackable_count_delta) {
      return -1;
    }
    if (item_id == 0) {
      if (requested_count > 0 && !carry_gold::CanMutateWallet(user_)) {
        return -1;
      }
      if (requested_count < 0) {
        return -1;
      }
      const unsigned int before = desired_.get_money();
      const int money_limit =
          carry_gold::LimitForUser(user_,
                                   G_CDataManager()->GetMoneyLimitPerLevel(
                                       user_->get_charac_level(), user_->get_acc_name()));
      const unsigned int available = before >= static_cast<unsigned int>(money_limit)
                                         ? 0u
                                         : static_cast<unsigned int>(money_limit) - before;
      const unsigned int actual = std::min(available, static_cast<unsigned int>(requested_count));
      const unsigned int final_money = before + actual;
      desired_.set_money(final_money);
      effect_journal_.RecordMoneyAdd(final_money, actual, static_cast<int>(money_reason));
      PushInsertedItem(inserted_slots, 0, 0, static_cast<int>(actual));
      ++inserted_count;
      continue;
    }

    CItem* const prototype = G_CDataManager()->find_item(item_id);
    if (!prototype) {
      return -1;
    }
    if (prototype->vtable_->is_avatar_item(prototype)) {
      if (item_reason != static_cast<eItemAddReason>(8) ||
          !PrepareAvatarItem(*prototype, item_id, inserted_slots, item_reason)) {
        return -1;
      }
      ++inserted_count;
      continue;
    }
    if (prototype->vtable_->is_creature_item(prototype) &&
        prototype->vtable_->get_item_type(prototype) == oldsrv::config::kEquipmentTypeCreature) {
      if (item_reason != static_cast<eItemAddReason>(8) ||
          !PrepareCreatureItem(*prototype, item_id, requested_count, inserted_slots, item_reason)) {
        return -1;
      }
      ++inserted_count;
      continue;
    }

    if (prototype->is_stackable()) {
      if (requested_count <= 0) {
        if (!preserve_existing_stackable_count_delta) {
          return -1;
        }
        Inven_Item item;
        item.reset();
        item.item_id_ = item_id;
        item.set_add_info(requested_count);
        prototype->vtable_->make_item(prototype, item);
        const int slot = ApplyExistingStackableCountDelta(item, *prototype, item_reason);
        if (slot < 0) {
          return -1;
        }
        PushInsertedItem(inserted_slots, slot, item.item_id_, item.get_add_info());
        ++inserted_count;
        continue;
      }
      Inven_Item item;
      item.reset();
      item.item_id_ = item_id;
      item.set_add_info(requested_count);
      prototype->vtable_->make_item(prototype, item);
      const int slot = lottery_transaction::PreviewInsertInventoryItem(
          desired_, item, item_reason, effect_journal_);
      if (slot < 0) {
        return -1;
      }
      PushInsertedItem(inserted_slots, slot, item.item_id_, item.get_add_info());
      ++inserted_count;
      continue;
    }

    for (int index = 0; index < requested_count; ++index) {
      Inven_Item item;
      item.reset();
      item.item_id_ = item_id;
      prototype->vtable_->make_item(prototype, item);
      const int slot = lottery_transaction::PreviewInsertInventoryItem(
          desired_, item, item_reason, effect_journal_);
      if (slot < 0) {
        return -1;
      }
      PushInsertedItem(inserted_slots, slot, item.item_id_, item.get_add_info());
      ++inserted_count;
    }
  }
  return inserted_count;
}


    bool Prepare() {
        if (!begun_ || prepared_ ||
            !effect_journal_.Prepare(*user_)) {
            return false;
        }
        prepared_ = true;
        return true;
    }

    bool Commit() {
        if (!begun_ || !prepared_ || committed_ || published_ ||
            user_->GetWinPoint() != initial_win_points_ ||
            !live_->commit_transaction_state(expected_, desired_)) {
            return false;
        }
        committed_ = true;
        return true;
    }

    bool Rollback() {
        if (!committed_) {
            ReleasePreparedEffects(true);
            return true;
        }
        if (!live_ ||
            !live_->commit_transaction_state(desired_, expected_)) {
            return false;
        }
        committed_ = false;
        ReleasePreparedEffects(true);
        return true;
    }

    void Publish() {
        if (!committed_ || published_ || !user_ || !live_) {
            return;
        }
        effect_journal_.Publish(*user_);
        for (std::vector<int>::const_iterator it =
                 win_point_deletions_.begin();
             it != win_point_deletions_.end();
             ++it) {
            user_->UseWinPoint(*it, static_cast<eWPSubReason>(3));
        }
        for (std::vector<PreparedAvatar>::iterator avatar = avatars_.begin();
             avatar != avatars_.end();
             ++avatar) {
            if (avatar->db_stream) {
                GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q,
                                            avatar->db_stream);
                avatar->db_stream = 0;
            }
            CUser_history_log(user_)->AvatarItemAdd(
                avatar->item_id,
                -1,
                avatar->ipg_no,
                static_cast<eAvatarItemAddReason>(avatar->reason));
        }
        for (std::vector<PreparedCreature>::iterator creature =
                 creatures_.begin();
             creature != creatures_.end();
             ++creature) {
            if (creature->sender) {
                (void)creature->sender->Send();
                delete creature->sender;
                creature->sender = 0;
            }
            live_->WriteCreatureLog(static_cast<INVEN_TYPE>(3),
                                    creature->item.item_id_,
                                    creature->resulting_count,
                                    creature->added_count,
                                    creature->item.item_category_,
                                    creature->reason);
            user_creature::CCreatureMgr* const manager =
                live_->GetCreatureMgrW();
            if (manager) {
                manager->setTempExpireTime(creature->temporary_expire_time);
            }
        }
        published_ = true;
    }

private:
    QuestInventoryTransaction(const QuestInventoryTransaction&);
    QuestInventoryTransaction& operator=(const QuestInventoryTransaction&);

    struct PreparedAvatar {
        PreparedAvatar()
            : manager(0), temporary_key(0), item_id(0), slot(-1), reason(0),
              db_stream(0) {
            std::memset(ipg_no, 0, sizeof(ipg_no));
        }

        WongWork::CAvatarItemMgr* manager;
        int temporary_key;
        int item_id;
        int slot;
        int reason;
        char ipg_no[24];
        Stream* db_stream;
    };

    struct PreparedCreature {
        PreparedCreature()
            : sender(0), slot(-1), resulting_count(0), added_count(0),
              temporary_expire_time(0), reason(static_cast<eItemAddReason>(0)) {
            item.reset();
        }

        user_creature::CDBMsgSender* sender;
        Inven_Item item;
        int slot;
        int resulting_count;
        int added_count;
        int temporary_expire_time;
        eItemAddReason reason;
    };

    static void PushDeletedItem(std::vector<int>& output,
                                int item_space,
                                int slot,
                                int value) {
        output.push_back(item_space);
        output.push_back(slot);
        output.push_back(value);
    }

    static void PushInsertedItem(std::vector<int>& output,
                                 int slot,
                                 int item_id,
                                 int value) {
        output.push_back(slot);
        output.push_back(item_id);
        output.push_back(value);
    }

    int ApplyExistingStackableCountDelta(const Inven_Item& item,
                                         const CItem& prototype,
                                         eItemAddReason committed_reason) {
        // erase_repeated_item deliberately emits zero/negative residuals for
        // CMD31 dependency grants.  The original insert_event_items path feeds
        // that signed delta back into the existing stack, normalizing the
        // aggregate count to the quest's requested baseline.  Apply it with
        // widened arithmetic directly to the detached preview: the legacy
        // INT_MAX overflow guard is not safe for a negative delta, and no live
        // history/DB side effect may escape before the transaction commits.
        if (item.item_id_ <= 1 || item.item_category_ == 1 ||
            item.IsCreatureItemType() || item.item_category_ == 8 ||
            item.get_add_info() > 0) {
            return -1;
        }
        Inven_Item* target = 0;
        int slot = 3;
        for (; slot <= 8; ++slot) {
            Inven_Item* const candidate = desired_.GetInvenRef(1, slot);
            if (candidate && candidate->item_id_ == item.item_id_ &&
                monster_card_upgrade_state::CanStackTogether(*candidate, item)) {
                target = candidate;
                break;
            }
        }
        if (!target) {
            int start = 0;
            int end = 0;
            desired_.StartEndPos(
                static_cast<Inven_Item::ITEM_TYPE>(item.item_category_),
                start,
                end);
            for (slot = start; slot <= end; ++slot) {
                Inven_Item* const candidate = desired_.GetInvenRef(1, slot);
                if (candidate && candidate->item_id_ == item.item_id_ &&
                    monster_card_upgrade_state::CanStackTogether(*candidate, item)) {
                    target = candidate;
                    break;
                }
            }
        }
        if (!target ||
            desired_.CheckValidSlot(static_cast<INVEN_TYPE>(1), slot) != 1) {
            return -1;
        }

        const int64_t resulting_count =
            static_cast<int64_t>(target->get_add_info()) +
            static_cast<int64_t>(item.get_add_info());
        const int stackable_limit =
            static_cast<const CStackableItem&>(prototype).getStackableLimit();
        if (resulting_count < 0 || resulting_count > stackable_limit) {
            return -1;
        }
        target->set_add_info(static_cast<int>(resulting_count));
        const Inven_Item resulting_item = desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(1), slot);
        effect_journal_.RecordItemAdd(1,
                                      resulting_item.get_add_info(),
                                      item.get_add_info(),
                                      item,
                                      static_cast<int>(committed_reason));
        return slot;
    }

    bool DeleteInventoryItem(INVEN_TYPE inventory_type,
                             int slot,
                             int count,
                             eItemDelReason reason) {
        if (count <= 0 ||
            desired_.CheckValidSlot(inventory_type, slot) != 1) {
            return false;
        }
        const Inven_Item before = desired_.GetInvenSlot(inventory_type, slot);
        if (!before.item_id_ ||
            (before.item_category_ != 1 && before.get_add_info() < count) ||
            desired_.delete_item(inventory_type,
                                 slot,
                                 count,
                                 reason,
                                 false) != 1) {
            return false;
        }
        const Inven_Item after = desired_.GetInvenSlot(inventory_type, slot);
        if (before.item_category_ == 1) {
            effect_journal_.RecordItemDelete(
                inventory_type, 0, 1, before, static_cast<int>(reason));
        } else if (before.get_add_info() == count) {
            effect_journal_.RecordItemDelete(inventory_type,
                                             0,
                                             count,
                                             before,
                                             static_cast<int>(reason));
        } else {
            effect_journal_.RecordItemDelete(inventory_type,
                                             after.get_add_info(),
                                             count,
                                             after,
                                             static_cast<int>(reason));
        }
        if (after.item_id_ != before.item_id_ &&
            reason != static_cast<eItemDelReason>(7) &&
            reason != static_cast<eItemDelReason>(37)) {
            if (reason == static_cast<eItemDelReason>(13)) {
                effect_journal_.RecordUpgradeDisjoint(
                    static_cast<unsigned int>(before.item_id_),
                    static_cast<unsigned int>(before.GetUpgrade()));
            }
            effect_journal_.RecordEventWeaponRemoved(
                static_cast<unsigned int>(before.item_id_));
        }
        return true;
    }

    bool PrepareAvatarItem(const CItem& prototype,
                           int item_id,
                           std::vector<int>& inserted_slots,
                           eItemAddReason reason) {
        WongWork::CAvatarItemMgr* const manager =
            live_->GetAvatarItemMgrW();
        const int open_slots = desired_.get_avatar_inventory_open_slot_count();
        if (!manager || open_slots <= 0) {
            return false;
        }
        int slot = 0;
        for (; slot < open_slots; ++slot) {
            const Inven_Item* const item = desired_.GetInvenRef(2, slot);
            if (item && !item->item_id_) {
                break;
            }
        }
        if (slot >= open_slots) {
            return false;
        }

        stAvatarEmblemInfo_t emblem;
        emblem.init();
        static_cast<const CEquipItem&>(prototype).getAvatarSocket(
            static_cast<char>(-1), emblem);
        char ipg_no[24];
        WongWork::CGenUniqueNo::genIPGNo(
            static_cast<WongWork::CGenUniqueNo::ENUM_IPGNO_TYPE>(2),
            static_cast<unsigned int>(user_->getCurCharacNo()),
            ipg_no);
        const int temporary_key = manager->RegistNotAssignedAvatarItem(
            prototype.getUsablePeriod(),
            OS_API::GetDateTimeTick(),
            ipg_no,
            false,
            emblem);

        PreparedAvatar avatar;
        avatar.manager = manager;
        avatar.temporary_key = temporary_key;
        avatar.item_id = item_id;
        avatar.slot = slot;
        avatar.reason = static_cast<int>(reason);
        std::memcpy(avatar.ipg_no, ipg_no, sizeof(avatar.ipg_no));
        avatars_.push_back(avatar);

        Inven_Item* const planned = desired_.GetInvenRef(2, slot);
        if (!planned) {
            return false;
        }
        planned->reset();
        planned->item_id_ = item_id;
        planned->add_info_ = temporary_key;
        planned->item_category_ = 8;
        planned->avatar_select_ = 0;
        planned->seal_or_state_ = 0;
        planned->extend_info_ = 0;
        planned->ResetItemAttr();

        Stream* const stream =
            GlobalData::stream_pool()->Acquire("quest_inventory.cpp", 1);
        if (!stream) {
            return false;
        }
        CStreamGuard guard(stream, false);
        *guard << 49;
        *guard << user_->GetUID();
        SIG_AVATAR_INSERT* const payload =
            guard.GetInBuffer<SIG_AVATAR_INSERT>();
        if (!payload) {
            GlobalData::stream_pool()->Free(stream);
            return false;
        }
        const int expire_date = manager->GetExpireDate(temporary_key);
        payload->set(user_->get_charac_no(-1),
                     static_cast<uint32_t>(item_id),
                     slot + oldsrv::config::kAvatarInventorySlotBase,
                     expire_date,
                     false,
                     0,
                     ipg_no,
                     0,
                     0);
        payload->setJewelSocket(emblem);
        stAvatarExpansionInfo_t expansion;
        expansion.init();
        payload->expansion_info = expansion;
        avatars_.back().db_stream = stream;

        PushInsertedItem(
            inserted_slots,
            slot,
            item_id,
            manager->GetRemainDate(
                temporary_key, GlobalData::s_systemTime_.getCurSec()));
        return true;
    }

    bool PrepareCreatureItem(const CItem& prototype,
                             int item_id,
                             int requested_count,
                             std::vector<int>& inserted_slots,
                             eItemAddReason reason) {
        Inven_Item item;
        item.reset();
        item.item_id_ = item_id;
        G_CDataManager()->get_item_list()->create_item(
            ENUM_ITEM_CREATE_TYPE_DEFAULT, item, requested_count);
        if (item.item_category_ != 5u ||
            !user_creature::CCreatureItemConverter::SetEggItem(&item)) {
            return false;
        }
        const int slot = desired_.insertItemIntoInventory(
            item, static_cast<eItemAddReason>(2), false, true);
        if (slot < 0) {
            return false;
        }

        user_creature::CCreatureMgr* const manager =
            live_->GetCreatureMgrW();
        if (!manager) {
            return false;
        }
        user_creature::CDBMsgSender* const sender =
            new (std::nothrow) user_creature::CDBMsgSender(
                static_cast<ENUM_INTERNALPACKET>(135), user_);
        if (!sender ||
            !sender->InsertCreatureItem(user_,
                                        &item,
                                        slot,
                                        static_cast<int>(reason),
                                        manager->GetCreatureItemSize(),
                                        prototype.getUsablePeriod(),
                                        prototype.getExpirationDate())) {
            delete sender;
            return false;
        }

        PreparedCreature creature;
        creature.sender = sender;
        creature.item = desired_.GetInvenSlot(static_cast<INVEN_TYPE>(3),
                                              slot);
        creature.slot = slot;
        creature.resulting_count = creature.item.get_add_info();
        creature.added_count = item.isEquipableItemType()
                                   ? 1
                                   : item.get_add_info();
        creature.reason = reason;
        creature.temporary_expire_time =
            prototype.getUsablePeriod() != 0 ||
                    prototype.getExpirationDate() == 0
                ? 86400 * prototype.getUsablePeriod()
                : prototype.getExpirationDate() - OS_API::GetDateTimeTick();
        creatures_.push_back(creature);
        PushInsertedItem(inserted_slots, slot, item_id, requested_count);
        return true;
    }

    void ReleasePreparedEffects(bool cancel_avatar_reservations) {
        for (std::vector<PreparedAvatar>::iterator avatar = avatars_.begin();
             avatar != avatars_.end();
             ++avatar) {
            if (avatar->db_stream) {
                GlobalData::stream_pool()->Free(avatar->db_stream);
                avatar->db_stream = 0;
            }
            if (cancel_avatar_reservations && avatar->manager) {
                avatar->manager->UnRegistNotAssignedAvatarItem(
                    avatar->temporary_key);
                avatar->manager = 0;
            }
        }
        for (std::vector<PreparedCreature>::iterator creature =
                 creatures_.begin();
             creature != creatures_.end();
             ++creature) {
            delete creature->sender;
            creature->sender = 0;
        }
    }

    CUser* user_;
    CInventory* live_;
    InventoryMemory expected_memory_;
    InventoryMemory desired_memory_;
    CInventory expected_;
    CInventory desired_;
    lottery_transaction::InventoryEffectJournal effect_journal_;
    std::vector<PreparedAvatar> avatars_;
    std::vector<PreparedCreature> creatures_;
    std::vector<int> win_point_deletions_;
    int initial_win_points_;
    int projected_win_points_;
    bool begun_;
    bool prepared_;
    bool committed_;
    bool published_;
};

}  // namespace quest_inventory_transaction

#endif  // OLDSRV_OLD_GAME_PROGRESSION_QUEST_QUEST_INVENTORY_TRANSACTION_H_
