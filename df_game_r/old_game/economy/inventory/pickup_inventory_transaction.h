#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_PICKUP_INVENTORY_TRANSACTION_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_PICKUP_INVENTORY_TRANSACTION_H_

#include <cstring>
#include <vector>

#include "common/manager/os_api.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/gen_unique_no.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"

// A pickup must serialize the exact destination slot before it can publish
// either the inventory or the map-item removal.  This object builds a full
// detached inventory image, prepares all fallible history capacity, and
// publishes the image only after the caller has finalized NOTI39.
class PreparedPickupInventory {
public:
    PreparedPickupInventory()
        : user_(0), live_(0), slot_(-1), resulting_count_(0),
          added_count_(0), creature_item_(false), ready_(false),
          committed_(false) {}

    


bool Prepare(CUser* user, const Inven_Item& item, eItemAddReason committed_reason) {
  tower_quickslot::ScopedInsertContext tower_insert_context(user);
  user_ = user;
  live_ = user ? user->getCurCharacInvenW() : 0;
  slot_ = -1;
  resulting_count_ = 0;
  added_count_ = 0;
  creature_item_ = false;
  ready_ = false;
  committed_ = false;
  effect_journal_.Clear();
  std::memcpy(&item_, &item, sizeof(item_));
  committed_reason_ = committed_reason;
  if (!live_ || item.isAvatarItemType()) {
    return false;
  }

  expected_.SetInventoryMemory(&expected_memory_);
  desired_.SetInventoryMemory(&desired_memory_);
  if (!expected_.copy_transaction_state(*live_) || !desired_.copy_transaction_state(expected_)) {
    return false;
  }
  // Detached insertion must not emit history, DB-log, or transient
  // notifications through the live CUser while the packet is pending.
  desired_.set_parent(0);

  if (item.IsCreatureItemType()) {
    Inven_Item candidate;
    std::memcpy(&candidate, &item, sizeof(candidate));
    slot_ =
        desired_.insertItemIntoInventory(candidate, static_cast<eItemAddReason>(2), false, true);
    if (slot_ < 0) {
      return false;
    }
    const Inven_Item committed_item = desired_.GetInvenSlot(static_cast<INVEN_TYPE>(3), slot_);
    resulting_count_ = committed_item.get_add_info();
    added_count_ = item.isEquipableItemType() ? 1 : item.get_add_info();
    creature_item_ = true;
  } else {
    slot_ = lottery_transaction::PreviewInsertInventoryItem(
        desired_, item, committed_reason, effect_journal_);
    if (slot_ < 0 || !effect_journal_.Prepare(*user)) {
      return false;
    }
  }
  ready_ = true;
  return true;
}


    int GetSlot() const { return slot_; }

    bool Commit() {
        if (!ready_ || committed_ || !live_ ||
            !live_->commit_transaction_state(expected_, desired_)) {
            return false;
        }
        committed_ = true;
        return true;
    }

    void Publish() {
        if (!committed_ || !user_ || !live_) {
            return;
        }
        if (creature_item_) {
            live_->WriteCreatureLog(static_cast<INVEN_TYPE>(3),
                                    item_.item_id_,
                                    resulting_count_,
                                    added_count_,
                                    item_.item_category_,
                                    committed_reason_);
        } else {
            effect_journal_.Publish(*user_);
        }
    }

private:
    PreparedPickupInventory(const PreparedPickupInventory&);
    PreparedPickupInventory& operator=(const PreparedPickupInventory&);

    CUser* user_;
    CInventory* live_;
    InventoryMemory expected_memory_;
    InventoryMemory desired_memory_;
    CInventory expected_;
    CInventory desired_;
    lottery_transaction::InventoryEffectJournal effect_journal_;
    Inven_Item item_;
    eItemAddReason committed_reason_;
    int slot_;
    int resulting_count_;
    int added_count_;
    bool creature_item_;
    bool ready_;
    bool committed_;
};

// Avatar insertion owns a second manager in addition to the inventory table.
// Reserve its temporary manager record during prepare and cancel it through
// RAII on every packet-build failure.  Commit writes the already-reserved
// record into the exact pre-serialized slot; it performs no allocation or
// alternate-slot search after the inventory precondition is revalidated.
class PreparedPickupAvatar {
public:
    PreparedPickupAvatar()
        : user_(0), inventory_(0), manager_(0), slot_(-1),
          temporary_key_(0), expire_date_(0), prepared_(false),
          committed_(false) {
        ipg_no_[0] = 0;
        emblem_.init();
        expansion_.init();
    }

    ~PreparedPickupAvatar() {
        if (prepared_ && !committed_ && manager_) {
            manager_->UnRegistNotAssignedAvatarItem(temporary_key_);
        }
    }

    bool Prepare(CUser* user,
                 const Inven_Item& source,
                 const CItem& prototype,
                 eAvatarItemAddReason reason) {
        if (!user || !source.isAvatarItemType() ||
            !prototype.vtable_->is_avatar_item(&prototype)) {
            return false;
        }
        user_ = user;
        inventory_ = user->getCurCharacInvenW();
        manager_ = inventory_ ? inventory_->GetAvatarItemMgrW() : 0;
        slot_ = inventory_
                    ? inventory_->tryInsertItemIntoInventory(source)
                    : -1;
        if (!manager_ || slot_ < 0) {
            return false;
        }

        const unsigned char avatar_select = static_cast<unsigned char>(
            source.avatar_select_);
        int usable_period = prototype.getUsablePeriod();
        const std::vector<stAvatarTypeSelect_t>* const selections =
            reinterpret_cast<const std::vector<stAvatarTypeSelect_t>*>(
                static_cast<const CEquipItem&>(prototype)
                    .getAvatarTypeSelect());
        if (selections && static_cast<size_t>(avatar_select) <
                              selections->size()) {
            usable_period = (*selections)[avatar_select].usable_period;
        }
        emblem_.init();
        static_cast<const CEquipItem&>(prototype).getAvatarSocket(
            avatar_select, emblem_);
        WongWork::CGenUniqueNo::genIPGNo(
            static_cast<WongWork::CGenUniqueNo::ENUM_IPGNO_TYPE>(5),
            static_cast<unsigned int>(user->getCurCharacNo()),
            ipg_no_);
        temporary_key_ = manager_->RegistNotAssignedAvatarItem(
            usable_period,
            OS_API::GetDateTimeTick(),
            ipg_no_,
            false,
            emblem_);

        planned_item_.reset();
        planned_item_.item_id_ = source.item_id_;
        planned_item_.add_info_ = temporary_key_;
        planned_item_.item_category_ = 8;
        planned_item_.avatar_select_ = 0;
        planned_item_.seal_or_state_ = 0;
        planned_item_.extend_info_ = 0;
        planned_item_.ResetItemAttr();
        expire_date_ = manager_->GetExpireDate(temporary_key_);
        expansion_.init();
        reason_ = reason;
        prepared_ = true;
        return true;
    }

    int GetSlot() const { return slot_; }

    bool Commit(const Inven_Item& source) {
        if (!prepared_ || committed_ || !inventory_ ||
            inventory_->tryInsertItemIntoInventory(source) != slot_ ||
            !inventory_->CommitPreparedAvatarIntoReservedSlot(
                planned_item_, slot_, reason_)) {
            return false;
        }
        // Parent and exact slot were validated above.  _SaveAvatarItem only
        // publishes the already-committed manager record to the DB queue.
        inventory_->_SaveAvatarItem(slot_,
                                    expire_date_,
                                    false,
                                    0,
                                    emblem_,
                                    ipg_no_,
                                    0,
                                    expansion_);
        committed_ = true;
        return true;
    }

private:
    PreparedPickupAvatar(const PreparedPickupAvatar&);
    PreparedPickupAvatar& operator=(const PreparedPickupAvatar&);

    CUser* user_;
    CInventory* inventory_;
    WongWork::CAvatarItemMgr* manager_;
    Inven_Item planned_item_;
    stAvatarEmblemInfo_t emblem_;
    stAvatarExpansionInfo_t expansion_;
    char ipg_no_[24];
    int slot_;
    int temporary_key_;
    int expire_date_;
    eAvatarItemAddReason reason_;
    bool prepared_;
    bool committed_;
};

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_PICKUP_INVENTORY_TRANSACTION_H_
