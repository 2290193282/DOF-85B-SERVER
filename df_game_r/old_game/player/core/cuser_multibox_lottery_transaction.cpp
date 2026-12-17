#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/player/core/multibox_lottery_rows.h"

#include <stdint.h>
#include <limits>
#include <utility>
#include <vector>

#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/in_game_advertisement_abi.h"
#include "common/manager/premium_public_abi.h"
#include "common/manager/statistics_runtime.h"
#include "common/manager/system_time.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/economy/shop/npc_dialog_value_types.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/player/core/cbooster_gage_runtime.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"

namespace {

const int kMultiBoxErrorInvalidItem = 17;
const int kMultiBoxErrorNoCapacity = 19;
const int kMultiBoxErrorRewardCapacity = 4;
const int kInventoryStackable = 1;
const int kItemDeleteLottery = 3;
const int kItemAddLottery = 3;
const int kEventCoinHistoryLottery = 2;
const int kValueStatisticLottery = 7;

const char kMultiBoxLotterySignature[] =
    "virtual int CUser::multibox_lottery_item(unsigned char,int,int)";
const char kCheckLockedMultiBoxSignature[] =
    "virtual int CUser::check_locked_multibox_error(CItem const*,int,bool)";

void TraceMultiBoxReject(const char* signature, const char* step,
                         int detail_a, int detail_b) {
    cMyTrace trace(signature, 0, 0);
    trace("multibox_reject step=%s detail=%d,%d", step, detail_a, detail_b);
}

bool IsAvatarItem(const CItem& item) {
    return item.vtable_->is_avatar_item(&item);
}

int ItemType(const CItem& item) {
    return item.vtable_->get_item_type(&item);
}

CBoosterGage* GetBoosterGage(const CUser& user) {
    return static_cast<CBoosterGage*>(user.GetCharacExpandData(
        static_cast<ENUM_CHARAC_EXPAND_TYPE>(17)));
}

bool HasUnrecoverableRandomBoxSideEffect(const Inven_Item& reward,
                                         const CItem& item) {
    // The inventory transaction deliberately excludes CAvatarItemMgr
    // persisted state; avatar insert dereferences the detached preview
    // parent CUser, so avatar rewards stay rejected here.
    // Creature rewards are no longer excluded: CEquipItem::make_item maps
    // equipment type [creature] (24) to item category 5 (artifacts to 6),
    // and those live in the creature_items_ array, which is part of the
    // transactional inventory image (copy_transaction_state /
    // commit_transaction_state) and inserts without touching CUser.
    // Cera-shop "special" goods (contract tickets and other account-effect
    // items, e.g. chn_blessed_box block 3 fallback item 43) are not rejected
    // either: PreviewRandomBoxReward routes them to
    // CCeraShop::ProcessSpecialItem after commit, so they apply their
    // account effect (contract time, expansions, ...) instead of occupying
    // inventory, matching the purchase/condition-event grant path.
    return IsAvatarItem(item) || reward.isAvatarItemType();
}

int PreviewRandomBoxReward(CInventory& preview,
                           Inven_Item reward,
                           int repeat_count,
                           lottery_transaction::InventoryEffectJournal& journal,
                           BoosterInsertedSlotList& inserted_slots,
                           int& response_slot,
                           bool& special_reward) {
    response_slot = -1;
    special_reward = false;
    if (repeat_count <= 0) {
        return kMultiBoxErrorInvalidItem;
    }

    if (reward.item_id_ == 1) {
        if (reward.get_add_info() <= 0 || reward.get_add_info() > 999) {
            return kMultiBoxErrorInvalidItem;
        }
        const int current_coin = preview.GetEventCoin();
        if (current_coin < 0) {
            return kMultiBoxErrorInvalidItem;
        }
        const int64_t added_coin =
            static_cast<int64_t>(reward.get_add_info()) * repeat_count;
        const int64_t resulting_coin =
            static_cast<int64_t>(current_coin) + added_coin;
        if (resulting_coin < 0 ||
            resulting_coin > std::numeric_limits<int>::max()) {
            return kMultiBoxErrorInvalidItem;
        }
        preview.SetEventCoin(static_cast<unsigned int>(resulting_coin));
        journal.RecordEventCoinAdd(
            static_cast<unsigned int>(resulting_coin),
            static_cast<unsigned int>(added_coin),
            kEventCoinHistoryLottery);
        return 0;
    }

    CItem* const item = G_CDataManager()->find_item(reward.item_id_);
    if (!item) {
        return kMultiBoxErrorInvalidItem;
    }
    if (HasUnrecoverableRandomBoxSideEffect(reward, *item)) {
        return kMultiBoxErrorInvalidItem;
    }

    int special_type = 0;
    int special_value = 0;
    bool special_unique = false;
    const bool special_item =
        g_map_premium_item_data.find(
            static_cast<unsigned long>(reward.item_id_)) !=
            g_map_premium_item_data.end() ||
        (GlobalData::s_pCeraShop != 0 &&
         GlobalData::s_pCeraShop->IsSpecialItem(reward.item_id_,
                                                special_type,
                                                special_value,
                                                special_unique) == 1);
    // Cera-shop special goods (contracts and other account-effect items)
    // never occupy inventory: the cera shop applies their effect directly,
    // following the condition-event reward precedent.  Item type 16 stays a
    // physical inventory item under the same precedent.  Preview only
    // validates the count and skips the capacity slot; the reward row still
    // reports the item and ProcessSpecialItem runs after the commit.
    if (special_item && ItemType(*item) != 16) {
        if (reward.get_add_info() <= 0) {
            return kMultiBoxErrorInvalidItem;
        }
        special_reward = true;
        return 0;
    }

    for (int repeat = 0; repeat < repeat_count; ++repeat) {
        response_slot = lottery_transaction::PreviewInsertInventoryItem(
            preview,
            reward,
            static_cast<eItemAddReason>(kItemAddLottery),
            journal);
        if (response_slot < 0) {
            return kMultiBoxErrorRewardCapacity;
        }
        inserted_slots.push_back(
            std::make_pair(response_slot, reward.GetItemSpace()));
    }
    return 0;
}

int ResolveAndPreviewRandomBoxRewards(
    const CItem* box,
    const std::vector<std::pair<Inven_Item, bool> >& candidates,
    int repeat_count,
    CInventory& preview,
    lottery_transaction::InventoryEffectJournal& journal,
    BoosterInsertedSlotList& inserted_slots,
    std::vector<std::pair<Inven_Item, bool> >& accepted,
    std::vector<int>& accepted_slots,
    std::vector<bool>& accepted_special) {
    if (!box || box->is_stackable() != 1 || repeat_count <= 0) {
        return kMultiBoxErrorInvalidItem;
    }

    const CStackableItem* const stackable_box =
        static_cast<const CStackableItem*>(box);
    std::vector<std::pair<Inven_Item, bool> > resolved;
    std::vector<int> resolved_slots;
    std::vector<bool> resolved_special;

    for (std::vector<std::pair<Inven_Item, bool> >::const_iterator candidate =
             candidates.begin();
         candidate != candidates.end(); ++candidate) {
        // A repeated/stacking insert can partially fill a temporary slot
        // before discovering that the whole reward does not fit.  Isolate
        // each candidate so its default reward starts from the last committed
        // preview state rather than a partially applied candidate.
        InventoryMemory candidate_memory;
        CInventory candidate_preview;
        candidate_preview.SetInventoryMemory(&candidate_memory);
        if (!candidate_preview.copy_transaction_state(preview)) {
            return kMultiBoxErrorInvalidItem;
        }
        candidate_preview.set_parent(0);

        lottery_transaction::InventoryEffectJournal candidate_journal;
        BoosterInsertedSlotList candidate_inserted_slots;
        int candidate_slot = -1;
        bool candidate_special = false;

        const int candidate_error = PreviewRandomBoxReward(
            candidate_preview,
            candidate->first,
            repeat_count,
            candidate_journal,
            candidate_inserted_slots,
            candidate_slot,
            candidate_special);
        if (candidate_error == 0) {
            if (!preview.copy_transaction_state(candidate_preview)) {
                return kMultiBoxErrorInvalidItem;
            }
            preview.set_parent(0);
            journal.Append(candidate_journal);
            inserted_slots.insert(inserted_slots.end(),
                                  candidate_inserted_slots.begin(),
                                  candidate_inserted_slots.end());
            resolved.push_back(*candidate);
            resolved_slots.push_back(candidate_slot);
            resolved_special.push_back(candidate_special);
            continue;
        }
        // Capacity and ungrantable rolls (missing template, avatar/creature
        // rewards this transaction cannot deliver) both degrade to the box
        // default item instead of failing the whole open.
        if (candidate_error != kMultiBoxErrorRewardCapacity &&
            candidate_error != kMultiBoxErrorInvalidItem) {
            return candidate_error;
        }

        std::vector<std::pair<Inven_Item, bool> > defaults;
        const_cast<CStackableItem*>(stackable_box)
            ->get_multibox_default_item(&defaults);
        if (defaults.empty()) {
            return kMultiBoxErrorRewardCapacity;
        }

        for (std::vector<std::pair<Inven_Item, bool> >::const_iterator fallback =
                 defaults.begin();
             fallback != defaults.end(); ++fallback) {
            int fallback_slot = -1;
            bool fallback_special = false;
            const int fallback_error = PreviewRandomBoxReward(
                preview,
                fallback->first,
                repeat_count,
                journal,
                inserted_slots,
                fallback_slot,
                fallback_special);
            if (fallback_error != 0) {
                return fallback_error;
            }
            resolved.push_back(*fallback);
            resolved_slots.push_back(fallback_slot);
            resolved_special.push_back(fallback_special);
        }
    }

    accepted.swap(resolved);
    accepted_slots.swap(resolved_slots);
    accepted_special.swap(resolved_special);
    return 0;
}

bool BuildMultiBoxLotterySuccessPacket(
    PacketGuard& packet,
    unsigned char raw_family,
    bool booster_bonus,
    int box_slot,
    int material_slot,
    const std::vector<RandomBoxResultRow>& rows) {
    if (rows.size() >
        static_cast<size_t>(std::numeric_limits<unsigned short>::max())) {
        return false;
    }

    packet.clear();
    packet.put_header(1, ENUM_CMDPACKET_USE_RANDOMBOX_ITEM);
    packet.put_byte(1);
    packet.put_byte(raw_family);

    // Only family 4 consumes this presentation flag in the recovered target
    // reader.  Other families keep the reserved prefix byte at zero.
    const unsigned char double_reward_presentation_flag =
        raw_family == 4u && booster_bonus ? 1u : 0u;
    packet.put_byte(double_reward_presentation_flag);
    packet.put_short(box_slot);
    packet.put_short(material_slot);
    packet.put_short(static_cast<int>(rows.size()));

    for (std::vector<RandomBoxResultRow>::const_iterator row = rows.begin();
         row != rows.end();
         ++row) {
        packet.put_short(row->inserted_slot);
        packet.put_int(row->item.item_id_);
        packet.put_int(row->reported_add_info);
        packet.put_short(row->item.avatar_select_);
        packet.put_byte(row->item.GetItemAttr());
        if (raw_family == 5u) {
            // Family 5 keeps its own inline client row reader (22 bytes/row).
            packet.get()->put_random_box_result_item(row->item, raw_family, 0);
        } else {
            // Families 0..4 read rows through the shared sub_B06C30 grammar,
            // identical to the CMD935 expand response rows: i32 expiration,
            // u8 option count, u16 effect, u8 sub-list count, then
            // u16/u8/u16/u8/u8.  28 bytes/row; emitting the shorter family-5
            // row here desyncs the reader and hangs the client.
            packet.put_int(0);
            packet.put_byte(0);
            packet.put_short(0);
            packet.put_byte(0);
            packet.put_short(0);
            packet.put_byte(0);
            packet.put_short(0);
            packet.put_byte(0);
            packet.put_byte(0);
        }
    }
    if (packet.getLastError()) {
        return false;
    }
    packet.finalize(true);
    return packet.is_finallized() && !packet.getLastError();
}

}  // namespace

namespace {
std::vector<RandomBoxResultRow>* g_cn935_row_sink = 0;
}  // namespace

void Cn935RowSinkBegin(std::vector<RandomBoxResultRow>* sink) {
    g_cn935_row_sink = sink;
}

void Cn935RowSinkEnd() {
    g_cn935_row_sink = 0;
}

void Cn935RowSinkAppend(const std::vector<RandomBoxResultRow>& rows) {
    if (g_cn935_row_sink) {
        g_cn935_row_sink->insert(g_cn935_row_sink->end(),
                                 rows.begin(),
                                 rows.end());
    }
}

// IDA_EA: 0x8675EDC
// IDA_NAME: _ZN5CUser20check_multibox_errorEi
// DEMANGLED: CUser::check_multibox_error(int)
int CUser::check_multibox_error(int required_empty_slots) {
    const CInventory* const inventory = getCurCharacInvenR();
    const Inven_Item::ITEM_TYPE checked_types[] = {
        static_cast<Inven_Item::ITEM_TYPE>(1),
        static_cast<Inven_Item::ITEM_TYPE>(2),
        static_cast<Inven_Item::ITEM_TYPE>(3),
        static_cast<Inven_Item::ITEM_TYPE>(10),
        static_cast<Inven_Item::ITEM_TYPE>(5),
    };

    for (unsigned int index = 0;
         index != sizeof(checked_types) / sizeof(checked_types[0]); ++index) {
        if (inventory->check_empty_count(checked_types[index],
                                         required_empty_slots) != 1) {
            return kMultiBoxErrorNoCapacity;
        }
    }
    return 0;
}

// IDA_EA: 0x8675FD2
// IDA_NAME: _ZN5CUser27check_locked_multibox_errorEPK5CItemib
// DEMANGLED: CUser::check_locked_multibox_error(CItem const*,int,bool)
int CUser::check_locked_multibox_error(const CItem* box,
                                       int material_slot,
                                       bool booster_is_full) {
    (void)booster_is_full;
    const CInventory* const inventory = getCurCharacInvenR();
    const Inven_Item material = inventory->GetInvenSlot(
        kInventoryStackable, material_slot);
    CItem* const material_data = G_CDataManager()->find_item(material.item_id_);

    if (!box || !material_data || box->is_stackable() != 1 ||
        ItemType(*box) != 26 || material_data->is_stackable() != 1 ||
        ItemType(*material_data) != 1) {
        TraceMultiBoxReject(kCheckLockedMultiBoxSignature, "prototype",
                            box ? ItemType(*box) : -1,
                            material_data ? ItemType(*material_data) : -1);
        return kMultiBoxErrorInvalidItem;
    }

    const MultiBoxLotteryInfo& lottery_info =
        static_cast<const CStackableItem*>(box)->multibox_lottery_info();
    if (lottery_info.required_material_item_id() <= 0 ||
        lottery_info.required_material_count() == 0u ||
        material_data->get_index() !=
            lottery_info.required_material_item_id() ||
        material.get_add_info() <
            static_cast<int>(lottery_info.required_material_count())) {
        TraceMultiBoxReject(kCheckLockedMultiBoxSignature, "material",
                            lottery_info.required_material_item_id(),
                            material.item_id_);
        return kMultiBoxErrorInvalidItem;
    }

    // Capacity is reward-category dependent.  It is validated cumulatively on
    // a detached inventory preview after the exact box/material deletion has
    // been simulated; the old blanket "two slots in every category" check
    // incorrectly rejected coin-only rewards and over/under-counted stacks.
    return 0;
}

// IDA_EA: 0x86761E0
// IDA_NAME: _ZN5CUser29check_unlocked_multibox_errorEPK5CItemi
// DEMANGLED: CUser::check_unlocked_multibox_error(CItem const*,int)
int CUser::check_unlocked_multibox_error(const CItem* box,
                                         int expected_count) {
    if (!box || box->is_stackable() != 1 ||
        (ItemType(*box) != 26 && ItemType(*box) != 27) ||
        expected_count != 0xffff) {
        return kMultiBoxErrorInvalidItem;
    }

    const MultiBoxLotteryInfo& lottery_info =
        static_cast<const CStackableItem*>(box)->multibox_lottery_info();
    // CN raw-family 4 is the only proven material-free writer.  Its exported
    // PVF records use either an empty removal record normalized to (-1,0), or
    // a positive placeholder item with count 0.  Count is the authoritative
    // consumption requirement; the placeholder id must not turn a zero-cost
    // target writer into a material-consuming route.
    if (lottery_info.required_material_count() != 0u) {
        return kMultiBoxErrorInvalidItem;
    }
    return 0;
}

// IDA_EA: 0x8676296
// IDA_NAME: _ZN5CUser27check_insert_lottery_rewardEPK5CItemRSt6vectorISt4pairI10Inven_ItembESaIS6_EES9_
// DEMANGLED: CUser::check_insert_lottery_reward(CItem const*,std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> &,std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> &)


int CUser::check_insert_lottery_reward(const CItem* box,
                                       std::vector<std::pair<Inven_Item, bool>>& candidates,
                                       std::vector<std::pair<Inven_Item, bool>>& accepted) {
  tower_quickslot::ScopedInsertContext tower_insert_context(this);
  InventoryMemory preview_memory;
  CInventory preview;
  preview.SetInventoryMemory(&preview_memory);
  if (!preview.copy_transaction_state(*getCurCharacInvenR())) {
    return kMultiBoxErrorInvalidItem;
  }
  preview.set_parent(0);
  lottery_transaction::InventoryEffectJournal ignored_journal;
  BoosterInsertedSlotList ignored_inserted_slots;
  std::vector<int> ignored_result_slots;
  std::vector<bool> ignored_result_special;
  return ResolveAndPreviewRandomBoxRewards(box,
                                           candidates,
                                           1,
                                           preview,
                                           ignored_journal,
                                           ignored_inserted_slots,
                                           accepted,
                                           ignored_result_slots,
                                           ignored_result_special);
}


// IDA_EA: 0x8675AC6
// IDA_NAME: _ZN5CUser27process_use_locked_multiboxEiiRSt6vectorISt4pairI10Inven_ItembESaIS3_EE
// DEMANGLED: CUser::process_use_locked_multibox(int,int,std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> &)
int CUser::process_use_locked_multibox(
    int box_slot,
    int material_slot,
    std::vector<std::pair<Inven_Item, bool> >& rewards) {
    // This ABI helper is the locked-input candidate builder.  The owning
    // transaction performs cumulative preview and the two-item commit only
    // after all reward branches have been validated.
    const Inven_Item box_item =
        getCurCharacInvenR()->GetInvenSlot(kInventoryStackable, box_slot);
    CItem* const box = G_CDataManager()->find_item(box_item.item_id_);
    CBoosterGage* const booster = GetBoosterGage(*this);
    if (!booster) {
        return kMultiBoxErrorInvalidItem;
    }
    const int error = check_locked_multibox_error(
        box, material_slot, booster->check_max_booster_gage(box_item.item_id_));
    if (error != 0) {
        return error;
    }

    CStackableItem* const stackable_box = static_cast<CStackableItem*>(box);
    const MultiBoxLotteryInfo& lottery_info =
        stackable_box->multibox_lottery_info();
    std::vector<std::pair<Inven_Item, bool> > candidates;
    stackable_box->get_multibox_lottery_item(&candidates);
    if (box_slot == material_slot) {
        return kMultiBoxErrorInvalidItem;
    }
    const CInventory* const inventory_read = getCurCharacInvenR();
    const Inven_Item current_box = inventory_read->GetInvenSlot(
        kInventoryStackable, box_slot);
    const Inven_Item current_material = inventory_read->GetInvenSlot(
        kInventoryStackable, material_slot);
    const int material_count =
        static_cast<int>(lottery_info.required_material_count());
    if (current_box.item_id_ != box_item.item_id_ ||
        current_box.get_add_info() < 1 ||
        current_material.item_id_ !=
            lottery_info.required_material_item_id() ||
        current_material.get_add_info() < material_count) {
        return kMultiBoxErrorInvalidItem;
    }

    rewards.swap(candidates);
    return 0;
}

// IDA_EA: 0x8675D0C
// IDA_NAME: _ZN5CUser29process_use_unlocked_multiboxEiiRSt6vectorISt4pairI10Inven_ItembESaIS3_EE
// DEMANGLED: CUser::process_use_unlocked_multibox(int,int,std::vector<std::pair<Inven_Item,bool>,std::allocator<std::pair<Inven_Item,bool>>> &)
int CUser::process_use_unlocked_multibox(
    int box_slot,
    int expected_count,
    std::vector<std::pair<Inven_Item, bool> >& rewards) {
    // Candidate construction is side-effect free; the owner enforces raw
    // family/PVF agreement and commits the box only after cumulative preview.
    const Inven_Item box_item =
        getCurCharacInvenR()->GetInvenSlot(kInventoryStackable, box_slot);
    CItem* const box = G_CDataManager()->find_item(box_item.item_id_);
    const int error = check_unlocked_multibox_error(box, expected_count);
    if (error != 0) {
        return error;
    }

    CStackableItem* const stackable_box = static_cast<CStackableItem*>(box);
    std::vector<std::pair<Inven_Item, bool> > candidates;
    stackable_box->get_multibox_lottery_item(&candidates);
    const Inven_Item current_box = getCurCharacInvenR()->GetInvenSlot(
        kInventoryStackable, box_slot);
    if (current_box.item_id_ != box_item.item_id_ ||
        current_box.get_add_info() < 1) {
        return kMultiBoxErrorInvalidItem;
    }
    rewards.swap(candidates);
    return 0;
}

// IDA_EA: 0x86767D2
// IDA_NAME: _ZN5CUser22use_multibox_statisticEj
// DEMANGLED: CUser::use_multibox_statistic(unsigned int)
void CUser::use_multibox_statistic(unsigned int box_item_id) {
    int box_category = 0;
    switch (box_item_id) {
        case 0x289749u:
            box_category = 2;
            break;
        case 0x28982du:
            SendRandomBoxStatistic(1,
                                   static_cast<ENUM_RANDOMBOX_ACTION_KIND>(1));
            return;
        case 0x380u:
            SendRandomBoxStatistic(0,
                                   static_cast<ENUM_RANDOMBOX_ACTION_KIND>(1));
            return;
    }
    SendRandomBoxStatistic(box_category,
                           static_cast<ENUM_RANDOMBOX_ACTION_KIND>(1));
}

// IDA_EA: 0x8674968 (restored transaction owner; target protocol adds family)


int CUser::multibox_lottery_item(unsigned char raw_family,
                                 int box_slot,
                                 int material_slot,
                                 bool suppress_success_response) {
  tower_quickslot::ScopedInsertContext tower_insert_context(this);
  // Every recovered target CMD208 writer emits one of the raw values 0..5.
  // Rejecting any other value before inventory mutation prevents selecting
  // an undefined response grammar.
  if (raw_family > 5u) {
    return kMultiBoxErrorInvalidItem;
  }

  const CInventory* const initial_inventory = getCurCharacInvenR();
  const Inven_Item box_item = initial_inventory->GetInvenSlot(kInventoryStackable, box_slot);
  {
    cMyTrace entry_trace(kMultiBoxLotterySignature, 0, 0);
    entry_trace("multibox_request uid=%d family=%u box_slot=%d "
                "material_slot=%d box_id=%u",
                static_cast<int>(get_unique_id()),
                static_cast<unsigned>(raw_family),
                box_slot,
                material_slot,
                box_item.item_id_);
  }
  CItem* const box = G_CDataManager()->find_item(box_item.item_id_);
  if (!box || box->is_stackable() != 1 || box_item.get_add_info() < 1) {
    TraceMultiBoxReject(
        kMultiBoxLotterySignature, "box", box_slot, static_cast<int>(box_item.item_id_));
    return kMultiBoxErrorInvalidItem;
  }

  const CStackableItem* const stackable_box = static_cast<const CStackableItem*>(box);
  const MultiBoxLotteryInfo& lottery_info = stackable_box->multibox_lottery_info();
  const bool material_free = material_slot == 0xffff;

  // TARGET_CLIENT_EVIDENCE: raw family 4 is emitted with material_slot
  // 0xFFFF (F97FE1/F981F3 and E59BDE/E59BF9).  Matching target PVF records
  // have required count 0: either (-1,0) after the proven empty-record
  // exception, or a positive zero-count placeholder such as (201,0).
  // Wire family, sentinel, and zero consumption must agree before entry.
  if (material_free) {
    if (raw_family != 4u || lottery_info.required_material_count() != 0u) {
      TraceMultiBoxReject(kMultiBoxLotterySignature,
                          "family",
                          static_cast<int>(raw_family),
                          static_cast<int>(lottery_info.required_material_count()));
      return kMultiBoxErrorInvalidItem;
    }
  } else if (raw_family == 4u) {
    TraceMultiBoxReject(kMultiBoxLotterySignature, "family", static_cast<int>(raw_family), -1);
    return kMultiBoxErrorInvalidItem;
  }

  CBoosterGage* const booster = GetBoosterGage(*this);
  if (!booster) {
    return kMultiBoxErrorInvalidItem;
  }

  std::vector<std::pair<Inven_Item, bool>> candidates;
  int error = 0;
  if (material_free) {
    error = process_use_unlocked_multibox(box_slot, material_slot, candidates);
  } else {
    error = process_use_locked_multibox(box_slot, material_slot, candidates);
  }
  if (error != 0) {
    TraceMultiBoxReject(kMultiBoxLotterySignature, "process", error, material_free ? 0 : 1);
    if (error == kMultiBoxErrorNoCapacity) {
      booster->send_error_state_packet(this, box_item.item_id_);
      return -1;
    }
    return error;
  }

  // The restored target at CBoosterGage::cal_booster_gage is a proven no-op.
  // Keep its return in the transaction model so a future evidence-backed
  // implementation must also satisfy the cumulative preview before commit.
  const bool booster_bonus = booster->cal_booster_gage(box_item.item_id_, this) != 0;
  const int repeat_count = booster_bonus ? G_CDataManager()->GetCeraShopEventMultiplier() : 1;
  if (repeat_count <= 0) {
    return kMultiBoxErrorInvalidItem;
  }

  InventoryMemory snapshot_memory;
  CInventory snapshot;
  snapshot.SetInventoryMemory(&snapshot_memory);
  if (!snapshot.copy_transaction_state(*initial_inventory)) {
    return kMultiBoxErrorInvalidItem;
  }

  InventoryMemory preview_memory;
  CInventory preview;
  preview.SetInventoryMemory(&preview_memory);
  if (!preview.copy_transaction_state(snapshot)) {
    return kMultiBoxErrorInvalidItem;
  }
  preview.set_parent(0);
  lottery_transaction::InventoryEffectJournal effect_journal;

  if (!lottery_transaction::PreviewDeleteInventoryItem(
          preview,
          static_cast<INVEN_TYPE>(kInventoryStackable),
          box_slot,
          1,
          static_cast<eItemDelReason>(kItemDeleteLottery),
          effect_journal)) {
    return kMultiBoxErrorInvalidItem;
  }
  if (!material_free) {
    const int material_count = static_cast<int>(lottery_info.required_material_count());
    if (box_slot == material_slot || material_count <= 0 ||
        !lottery_transaction::PreviewDeleteInventoryItem(
            preview,
            static_cast<INVEN_TYPE>(kInventoryStackable),
            material_slot,
            material_count,
            static_cast<eItemDelReason>(kItemDeleteLottery),
            effect_journal)) {
      return kMultiBoxErrorInvalidItem;
    }
  }

  BoosterInsertedSlotList inserted_slots;
  std::vector<std::pair<Inven_Item, bool>> rewards;
  std::vector<int> reward_slots;
  std::vector<bool> reward_special;
  error = ResolveAndPreviewRandomBoxRewards(box,
                                            candidates,
                                            repeat_count,
                                            preview,
                                            effect_journal,
                                            inserted_slots,
                                            rewards,
                                            reward_slots,
                                            reward_special);
  if (error != 0) {
    TraceMultiBoxReject(kMultiBoxLotterySignature, "rewards", error, repeat_count);
    return error;
  }
  if (rewards.size() != reward_slots.size() || rewards.size() != reward_special.size()) {
    return kMultiBoxErrorInvalidItem;
  }

  std::vector<RandomBoxResultRow> sendable_rows;
  for (size_t reward_index = 0u; reward_index < rewards.size(); ++reward_index) {
    const Inven_Item& reward = rewards[reward_index].first;
    // Special rewards have no inventory slot; report the box slot so the
    // client row reader still has a valid highlight target (0xFFFF would
    // terminate its row loop early).
    sendable_rows.push_back(
        RandomBoxResultRow(reward,
                           reward_special[reward_index] ? box_slot : reward_slots[reward_index],
                           reward.get_add_info()));
  }

  std::vector<unsigned int> statistic_values(rewards.size(), 0u);
  for (size_t reward_index = 0u; reward_index < rewards.size(); ++reward_index) {
    Inven_Item price_item = rewards[reward_index].first;
    const Inven_Item& reward = price_item;
    if (reward.item_id_ == 1) {
      continue;
    }
    CItem* const item = G_CDataManager()->find_item(reward.item_id_);
    if (!item || HasUnrecoverableRandomBoxSideEffect(reward, *item)) {
      return kMultiBoxErrorInvalidItem;
    }
    int sell_price = 0;
    if (reward.avatar_select_ > static_cast<uint16_t>(std::numeric_limits<short>::max())) {
      return kMultiBoxErrorInvalidItem;
    }
    G_Store()->GetSellItemPrice(
        price_item, item, static_cast<short>(reward.avatar_select_), false, sell_price);
    int64_t statistic_value = static_cast<int64_t>(sell_price);
    if (booster_bonus) {
      statistic_value *= static_cast<int64_t>(repeat_count);
    }
    if (statistic_value < 0 ||
        statistic_value > static_cast<int64_t>(std::numeric_limits<unsigned int>::max())) {
      return kMultiBoxErrorInvalidItem;
    }
    statistic_values[reward_index] = static_cast<unsigned int>(statistic_value);
  }

  PacketGuard success_response;
  if (!BuildMultiBoxLotterySuccessPacket(
          success_response, raw_family, booster_bonus, box_slot, material_slot, sendable_rows) ||
      !effect_journal.Prepare(*this)) {
    return kMultiBoxErrorInvalidItem;
  }

  CInventory* const inventory = getCurCharacInvenW();
  if (!inventory->commit_transaction_state(snapshot, preview)) {
    return kMultiBoxErrorInvalidItem;
  }
  effect_journal.Publish(*this);

  // Special rewards were excluded from the inventory transaction; apply
  // their account effects now that the committed state is live.  This must
  // stay after commit: some handlers insert derived items into the real
  // inventory, and the commit overwrites the whole inventory image.
  for (size_t reward_index = 0u; reward_index < rewards.size(); ++reward_index) {
    if (!reward_special[reward_index]) {
      continue;
    }
    const Inven_Item& reward = rewards[reward_index].first;
    const int64_t grant_count64 = static_cast<int64_t>(reward.get_add_info()) * repeat_count;
    if (grant_count64 <= 0 || grant_count64 > std::numeric_limits<int>::max()) {
      continue;
    }
    const int grant_count = static_cast<int>(grant_count64);
    int processing_result = 0;
    const int restrict_code = G_CDataManager()->get_item_list()->GetRestrictCode(reward.item_id_);
    const int current_seconds = GlobalData::s_systemTime_.getCurSec();
    std::vector<Inven_Item> output_items;
    WongWork::CCeraShop::stCeraShopItemParam_t item_param;
    const int handled = GlobalData::s_pCeraShop->ProcessSpecialItem(this,
                                                                    reward.item_id_,
                                                                    restrict_code,
                                                                    processing_result,
                                                                    current_seconds,
                                                                    true,
                                                                    output_items,
                                                                    item_param,
                                                                    0,
                                                                    0,
                                                                    false,
                                                                    grant_count);
    {
      cMyTrace trace(kMultiBoxLotterySignature, 0, 0);
      trace("multibox_special uid=%d item=%d count=%d handled=%d "
            "result=%d",
            static_cast<int>(get_unique_id()),
            reward.item_id_,
            grant_count,
            handled,
            processing_result);
    }
    if (handled != 0) {
      // Matches the inter-event reward precedent: a special handler
      // that reports failure delivers nothing; the trace above is the
      // diagnosis record.
      continue;
    }
    // No special handler accepted the item.  Mirror _processItem and
    // deliver it as a plain inventory grant rather than dropping it.
    Inven_Item grant;
    grant.item_id_ = reward.item_id_;
    G_CDataManager()->get_item_list()->create_item(
        ENUM_ITEM_CREATE_TYPE_DEFAULT, grant, grant_count);
    if (grant.item_id_ == 0 || grant.get_add_info() <= 0) {
      continue;
    }
    const int grant_slot = getCurCharacInvenW()->insertItemIntoInventory(
        grant, static_cast<eItemAddReason>(kItemAddLottery), true, false);
    if (grant_slot < 0) {
      cMyTrace trace(kMultiBoxLotterySignature, 0, 0);
      trace("multibox_special_fallback_full uid=%d item=%d count=%d",
            static_cast<int>(get_unique_id()),
            reward.item_id_,
            grant_count);
      continue;
    }
    SendUpdateItem(
        static_cast<eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(grant.GetItemSpace()), grant_slot);
  }

  if (!suppress_success_response) {
    Send(success_response);
  } else {
    Cn935RowSinkAppend(sendable_rows);
  }

  if (booster_bonus) {
    booster->log_booster_gage_bonus_reward(this, rewards);
  }

  // Statistics and the remaining outward notifications are post-commit
  // only.  No fallible preview/serialization path can reach them.
  for (size_t reward_index = 0u; reward_index < rewards.size(); ++reward_index) {
    if (rewards[reward_index].first.item_id_ == 1) {
      continue;
    }
    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(kValueStatisticLottery),
        this,
        statistic_values[reward_index]);
  }

  for (BoosterInsertedSlotList::const_iterator it = inserted_slots.begin();
       it != inserted_slots.end();
       ++it) {
    SendUpdateItem(static_cast<eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(it->second), it->first);
  }
  InGameADManagerInstance()->CheckFailMultiBoxLottery(this, rewards);

  for (std::vector<std::pair<Inven_Item, bool>>::const_iterator it = rewards.begin();
       it != rewards.end();
       ++it) {
    if (!it->second) {
      continue;
    }
    PacketGuard broadcast;
    broadcast.put_header(0, 86);
    broadcast.put_byte(4);
    broadcast.put_byte(1);
    broadcast.put_short(get_unique_id());
    broadcast.put_int(it->first.item_id_);
    // CLIENT_IDA_EVIDENCE: HandleServerBroadcastNotification subtype 4
    // (0xB5E237) consumes flag:u8 + uid:u16 + reward_item:i32 +
    // upgrade:u8 and has no box/source-item field.
    broadcast.put_byte(it->first.GetUpgrade());
    broadcast.finalize(true);
    G_GameWorld()->send_all(broadcast);
  }

  use_multibox_statistic(box_item.item_id_);
  return 0;
}


