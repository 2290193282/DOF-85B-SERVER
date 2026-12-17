#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_policy.h"

#include <stdint.h>
#include <atomic>
#include <limits>
#include <string.h>
#include <utility>

#include "common/config.h"
#include "old_game/player/core/action_point_packet_dispatchers.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "common/manager/money_log_abi.h"
#include "old_game/economy/inventory/inventory_public_abi.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/economy/inventory/lottery_diagnostics.h"
#include "common/manager/server_utility.h"
#include "common/manager/statistics_runtime.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/equipment/random_option_item_handle.h"
#include "old_game/economy/shop/npc_runtime.h"
#include "old_game/activity/schedule/freely_give_item.h"
#include "old_game/activity/schedule/shooting_star_dimension_pocket.h"
#include "old_game/economy/mall/cn_devil_contract_runtime.h"
#include "old_game/economy/mall/cn_devil_contract_effects.h"
#include "old_data/PVF/localization/cn_devil_contract_catalog.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/secu_gold_control_abi.h"

namespace lottery_diagnostics {
namespace {
std::atomic<unsigned> sampled_operations(0u);
std::atomic<bool> loaded_7036_logged(false);
__thread Scope* active_scope = 0;

bool ReserveSample(unsigned* sample) {
    unsigned seen = sampled_operations.load(std::memory_order_relaxed);
    while (seen < 64u) {
        if (sampled_operations.compare_exchange_weak(
                seen, seen + 1u, std::memory_order_relaxed)) {
            *sample = seen + 1u;
            return true;
        }
    }
    return false;
}
}

Scope::Scope(uint32_t source_id, int source_type, int character_no, int slot, bool nkpi)
    : previous_(active_scope), enabled_(false), nkpi_(nkpi), observed_(false),
      relative_(false), committed_(false), sample_(0), pairs_(0), fallback_count_(0),
      source_(source_id), fallback_id_(0), reward_id_(0), type_(source_type),
      character_(character_no), slot_(slot), picked_id_(-1), picked_count_(0),
      reward_count_(0), error_(0), limit_(0), roll_(0), stage_("incomplete") {
    if (source_type == 6 || source_type == 7 || source_type == 13)
        enabled_ = ReserveSample(&sample_);
    active_scope = this;
}

Scope::~Scope() {
    active_scope = previous_;
    if (!enabled_) return;
    const char* const grammar = !observed_ ? "no-roll" :
        type_ == 6 && source_ == 7036u && relative_ ? "cn7036-pairs" :
        type_ == 13 && relative_ ? "relative-triples" :
        type_ == 6 ? "legacy-fallback-pairs" : "fallback-triples";
    cMyTrace trace("LotteryDiagnosticV26", __LINE__, 5);
    trace("[LOTTERY_V26] sample=%u char=%d source=%u type=%d slot=%d nkpi=%d grammar=%s pairs=%u fallback=%u/%u roll_seen=%d roll=%lu limit=%lu picked=%d/%d reward=%u/%d stage=%s error=%d committed=%d",
          sample_, character_, source_, type_, slot_, nkpi_ ? 1 : 0,
          grammar, pairs_, fallback_id_, fallback_count_, observed_ ? 1 : 0,
          roll_, limit_, picked_id_, picked_count_, reward_id_, reward_count_,
          stage_, error_, committed_ ? 1 : 0);
}

void Scope::Reward(uint32_t id, int count) { reward_id_ = id; reward_count_ = count; }
void Scope::Stage(const char* stage, int error) { stage_ = stage; error_ = error; }
void Scope::Committed() { committed_ = true; stage_ = "committed"; }
void Scope::Observe(uint32_t source_id, unsigned pairs, uint32_t fallback_id,
                    unsigned fallback_count, unsigned long limit, unsigned long roll,
                    bool relative, int picked_id, int picked_count) {
    if (!enabled_ || source_id != source_) return;
    observed_ = true;
    pairs_ = pairs; fallback_id_ = fallback_id; fallback_count_ = fallback_count;
    limit_ = limit; roll_ = roll; relative_ = relative;
    picked_id_ = picked_id; picked_count_ = picked_count;
}

void ObserveRoll(uint32_t source_id, unsigned pairs, uint32_t fallback_id,
                 unsigned fallback_count, unsigned long limit, unsigned long roll,
                 bool relative, int picked_id, int picked_count) {
    if (active_scope) active_scope->Observe(source_id, pairs, fallback_id,
        fallback_count, limit, roll, relative, picked_id, picked_count);
}

void Record7036Load(bool nkpi, unsigned value_count, unsigned pairs,
                    uint32_t fallback_id, unsigned fallback_count,
                    bool adapter_used, bool valid) {
    bool expected = false;
    if (!loaded_7036_logged.compare_exchange_strong(
            expected, true, std::memory_order_relaxed)) return;
    cMyTrace trace("Lottery7036LoadV26", __LINE__, 5);
    trace("[LOTTERY_V26][LOAD7036] nkpi=%d values=%u pairs=%u fallback=%u/%u adapter=%d valid=%d",
          nkpi ? 1 : 0, value_count, pairs, fallback_id, fallback_count,
          adapter_used ? 1 : 0, valid ? 1 : 0);
}
}  // namespace lottery_diagnostics

bool CUser::ReserveDBLogItemCapacity(unsigned int additional_count) {
    const size_t current_size = db_log_items_.size();
    if (static_cast<size_t>(additional_count) >
        db_log_items_.max_size() - current_size) {
        return false;
    }
    db_log_items_.reserve(current_size + additional_count);
    return true;
}

bool CUser::CanAddDBLogItem(unsigned int item_id,
                            unsigned int count) const {
    for (std::vector<DBLogItemInfo>::const_iterator item =
             db_log_items_.begin();
         item != db_log_items_.end();
         ++item) {
        if (item->item_id == item_id) {
            return count <=
                   std::numeric_limits<unsigned int>::max() - item->count;
        }
    }
    return true;
}

namespace lottery_transaction {

InventoryEffectJournal::Effect::Effect()
    : kind(kItemDelete),
      inventory_type(0),
      value_1(0),
      value_2(0),
      reason(0),
      item_id(0u),
      count(0u),
      final_value(0u),
      requested_value(0u),
      item() {}

void InventoryEffectJournal::Clear() {
    effects_.clear();
}

void InventoryEffectJournal::Append(const InventoryEffectJournal& source) {
    effects_.insert(effects_.end(),
                    source.effects_.begin(),
                    source.effects_.end());
}

void InventoryEffectJournal::RecordItemDelete(int inventory_type,
                                              int remaining_count,
                                              int deleted_count,
                                              const Inven_Item& item,
                                              int reason) {
    Effect effect;
    effect.kind = kItemDelete;
    effect.inventory_type = inventory_type;
    effect.value_1 = remaining_count;
    effect.value_2 = deleted_count;
    effect.reason = reason;
    memcpy(&effect.item, &item, sizeof(effect.item));
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordUpgradeDisjoint(unsigned int item_id,
                                                   unsigned int upgrade) {
    Effect effect;
    effect.kind = kUpgradeDisjoint;
    effect.item_id = item_id;
    effect.value_1 = static_cast<int>(upgrade);
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordEventWeaponRemoved(unsigned int item_id) {
    Effect effect;
    effect.kind = kEventWeaponRemoved;
    effect.item_id = item_id;
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordDatabaseItemAdd(unsigned int item_id,
                                                   unsigned int count,
                                                   int log_type) {
    Effect effect;
    effect.kind = kDatabaseItemAdd;
    effect.item_id = item_id;
    effect.count = count;
    effect.reason = log_type;
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordItemAdd(int inventory_type,
                                           int resulting_count,
                                           int added_count,
                                           const Inven_Item& item,
                                           int reason) {
    Effect effect;
    effect.kind = kItemAdd;
    effect.inventory_type = inventory_type;
    effect.value_1 = resulting_count;
    effect.value_2 = added_count;
    effect.reason = reason;
    memcpy(&effect.item, &item, sizeof(effect.item));
    effects_.push_back(effect);
}

bool InventoryEffectJournal::UpdateItemAddSnapshot(
    size_t item_add_ordinal,
    const Inven_Item& item) {
    size_t current_ordinal = 0u;
    for (std::vector<Effect>::iterator effect = effects_.begin();
         effect != effects_.end();
         ++effect) {
        if (effect->kind != kItemAdd) {
            continue;
        }
        if (current_ordinal++ != item_add_ordinal) {
            continue;
        }
        memcpy(&effect->item, &item, sizeof(effect->item));
        return true;
    }
    return false;
}

void InventoryEffectJournal::RecordShootingStarNotification(
    unsigned int count) {
    Effect effect;
    effect.kind = kShootingStarNotification;
    effect.count = count;
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordMoneyAdd(unsigned int final_money,
                                            unsigned int added_money,
                                            int reason) {
    Effect effect;
    effect.kind = kMoneyAdd;
    effect.final_value = final_money;
    effect.count = added_money;
    effect.reason = reason;
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordMoneySubtract(
    unsigned int final_money,
    unsigned int used_money,
    unsigned int requested_money,
    int reason) {
    Effect effect;
    effect.kind = kMoneySubtract;
    effect.final_value = final_money;
    effect.count = used_money;
    effect.requested_value = requested_money;
    effect.reason = reason;
    effects_.push_back(effect);
}

void InventoryEffectJournal::RecordEventCoinAdd(unsigned int final_coin,
                                                unsigned int added_coin,
                                                int reason) {
    Effect effect;
    effect.kind = kEventCoinAdd;
    effect.final_value = final_coin;
    effect.count = added_coin;
    effect.reason = reason;
    effects_.push_back(effect);
}

bool InventoryEffectJournal::Prepare(CUser& user) const {
    size_t database_item_effects = 0u;
    std::vector<std::pair<unsigned int, unsigned int> > database_item_totals;
    for (std::vector<Effect>::const_iterator effect = effects_.begin();
         effect != effects_.end();
         ++effect) {
        if (effect->kind == kDatabaseItemAdd) {
            ++database_item_effects;
            bool accumulated = false;
            for (std::vector<std::pair<unsigned int, unsigned int> >::iterator
                     total = database_item_totals.begin();
                 total != database_item_totals.end();
                 ++total) {
                if (total->first != effect->item_id) {
                    continue;
                }
                if (effect->count >
                    std::numeric_limits<unsigned int>::max() -
                        total->second) {
                    return false;
                }
                total->second += effect->count;
                accumulated = true;
                break;
            }
            if (!accumulated) {
                database_item_totals.push_back(
                    std::make_pair(effect->item_id, effect->count));
            }
        }
    }
    if (database_item_effects >
        static_cast<size_t>(std::numeric_limits<unsigned int>::max())) {
        return false;
    }
    for (std::vector<std::pair<unsigned int, unsigned int> >::const_iterator
             total = database_item_totals.begin();
         total != database_item_totals.end();
         ++total) {
        if (!user.CanAddDBLogItem(total->first, total->second)) {
            return false;
        }
    }
    return user.ReserveDBLogItemCapacity(
        static_cast<unsigned int>(database_item_effects));
}

void InventoryEffectJournal::Publish(CUser& user) const {
    for (std::vector<Effect>::const_iterator effect = effects_.begin();
         effect != effects_.end();
         ++effect) {
        switch (effect->kind) {
            case kItemDelete:
                user.history_log().ItemDel(
                    static_cast<INVEN_TYPE>(effect->inventory_type),
                    effect->value_1,
                    effect->value_2,
                    effect->item,
                    static_cast<eItemDelReason>(effect->reason));
                break;
            case kUpgradeDisjoint:
                freely_give_item::OnUpgradeDisjoint(
                    &user,
                    effect->item_id,
                    static_cast<uint8_t>(effect->value_1),
                    true);
                break;
            case kEventWeaponRemoved:
                freely_give_item::OnEventWeaponRemoved(&user, effect->item_id);
                break;
            case kDatabaseItemAdd:
                user.AddDBLogItem(
                    effect->item_id,
                    effect->count,
                    static_cast<ENUM_DBLOG_ITEM_TYPE>(effect->reason));
                break;
            case kItemAdd:
                user.history_log().ItemAdd(
                    static_cast<INVEN_TYPE>(effect->inventory_type),
                    effect->value_1,
                    effect->value_2,
                    effect->item,
                    static_cast<eItemAddReason>(effect->reason));
                break;
            case kShootingStarNotification: {
                const unsigned int visual_count =
                    effect->count > 255u ? 255u : effect->count;
                shooting_star_dimension_pocket::NotifyShootingStarReceived(
                    &user, static_cast<uint8_t>(visual_count));
                break;
            }
            case kMoneyAdd:
                user.history_log().MoneyAdd(
                    static_cast<int>(effect->final_value),
                    static_cast<int>(effect->count),
                    static_cast<eMoneyAddReason>(effect->reason));
                write_log_gain_money(effect->reason,
                                     static_cast<int>(effect->count),
                                     &user);
                if (effect->count != 0u) {
                    reinterpret_cast<Secu_GoldControl*>(user.GetGoldControl())
                        ->AddGold(effect->count,
                                  static_cast<eMoneyAddReason>(effect->reason));
                }
                break;
            case kMoneySubtract:
                write_log_use_money(effect->reason,
                                    static_cast<int>(effect->count),
                                    &user);
                if (effect->count != 0u) {
                    reinterpret_cast<Secu_GoldControl*>(user.GetGoldControl())
                        ->SubGold(
                            effect->count,
                            static_cast<eMoneySubReason>(effect->reason));
                }
                if (effect->requested_value != 0u) {
                    user.history_log().MoneySub(
                        static_cast<int>(effect->final_value),
                        static_cast<int>(effect->requested_value),
                        static_cast<eMoneySubReason>(effect->reason));
                }
                break;
            case kEventCoinAdd:
                user.history_log().EventCoinAdd(
                    static_cast<int>(effect->final_value),
                    static_cast<int>(effect->count),
                    static_cast<eCoinAddReason>(effect->reason));
                user.SaveMoneyCoin();
                user.SendCoin();
                break;
        }
    }
}

bool PreviewDeleteInventoryItem(CInventory& preview,
                                INVEN_TYPE inventory_type,
                                int slot,
                                int count,
                                eItemDelReason reason,
                                InventoryEffectJournal& journal) {
    if (inventory_type != static_cast<INVEN_TYPE>(1) || slot == 0 ||
        count <= 0 || preview.CheckValidSlot(inventory_type, slot) != 1) {
        return false;
    }

    const Inven_Item before = preview.GetInvenSlot(inventory_type, slot);
    if (before.item_id_ == 0 ||
        (before.item_category_ != 1 && before.get_add_info() < count)) {
        return false;
    }
    if (preview.delete_item(inventory_type, slot, count, reason, false) != 1) {
        return false;
    }

    const Inven_Item after = preview.GetInvenSlot(inventory_type, slot);
    if (before.item_category_ == 1) {
        journal.RecordItemDelete(inventory_type, 0, 1, before, reason);
    } else if (before.get_add_info() == count) {
        journal.RecordItemDelete(
            inventory_type, 0, before.get_add_info(), before, reason);
    } else {
        journal.RecordItemDelete(
            inventory_type, after.get_add_info(), count, after, reason);
    }

    const bool removed_completely = after.item_id_ != before.item_id_;
    if (removed_completely && reason != static_cast<eItemDelReason>(7) &&
        reason != static_cast<eItemDelReason>(37)) {
        if (reason == static_cast<eItemDelReason>(13)) {
            journal.RecordUpgradeDisjoint(
                static_cast<unsigned int>(before.item_id_),
                static_cast<unsigned int>(before.GetUpgrade()));
        }
        journal.RecordEventWeaponRemoved(
            static_cast<unsigned int>(before.item_id_));
    }
    return true;
}

int PreviewInsertInventoryItem(CInventory& preview,
                               const Inven_Item& item,
                               eItemAddReason committed_reason,
                               InventoryEffectJournal& journal) {
    if (item.item_id_ <= 1 || item.IsCreatureItemType() ||
        item.item_category_ == 8 ||
        (item.item_category_ != 1 && item.get_add_info() <= 0)) {
        return -1;
    }

    const int inserted_slot = preview.insertItemIntoInventory(
        item, static_cast<eItemAddReason>(2), false, true);
    if (inserted_slot < 0 ||
        preview.CheckValidSlot(static_cast<INVEN_TYPE>(1), inserted_slot) != 1) {
        return -1;
    }

    const int log_type = G_CDataManager()->IsDBLogItem(
        static_cast<unsigned int>(item.item_id_));
    if (log_type != -1) {
        if (item.item_category_ == 1) {
            journal.RecordDatabaseItemAdd(
                static_cast<unsigned int>(item.item_id_), 1u, log_type);
        } else if (item.item_category_ == 2) {
            journal.RecordDatabaseItemAdd(
                static_cast<unsigned int>(item.item_id_),
                static_cast<unsigned int>(item.get_add_info()),
                log_type);
        }
    }

    const Inven_Item resulting_item = preview.GetInvenSlot(
        static_cast<INVEN_TYPE>(1), inserted_slot);
    if (item.item_category_ == 1) {
        journal.RecordItemAdd(1, 1, 1, item, committed_reason);
    } else {
        journal.RecordItemAdd(1,
                              resulting_item.get_add_info(),
                              item.get_add_info(),
                              item,
                              committed_reason);
    }
    if (item.item_id_ == 690000771 && item.get_add_info() > 0) {
        journal.RecordShootingStarNotification(
            static_cast<unsigned int>(item.get_add_info()));
    }
    return inserted_slot;
}

}  // namespace lottery_transaction

namespace {

const int kLotteryInventoryStackable = 1;
const int kLotteryCapacityFailure = 4;
const int kLotteryGoldInsufficient = 10;
const int kLotteryCharacterLevelFailure = 14;
const int kLotteryInvalidReward = 17;
const int kLotterySourceDeleteFailure = 17;
const int kLotterySourceNotFound = 21;
const int kLotteryMoneyLimitFailure = 22;
const int kLotteryDeleteReason = 3;
const int kLotteryAddReason = 3;
const int kLotteryMoneyAddReason = 23;
const int kLotteryMoneySubReason = 45;
const int kLotteryValueStatisticField = 7;

const unsigned int kLotteryFourBox = 2670497u;
const unsigned int kLotteryDelayedDeleteBox = 2670283u;

bool IsAvatarItem(const CItem& item) {
    return item.vtable_->is_avatar_item(&item);
}

bool IsCreatureItem(const CItem& item) {
    return item.vtable_->is_creature_item(&item);
}

int GetItemType(const CItem& item) {
    return item.vtable_->get_item_type(&item);
}

bool IsRandomOptionItem(const CItem& item) {
    return item.vtable_->is_random_option(&item) != 0;
}

int GetRandomOptionGrade(const CItem& item) {
    return item.vtable_->get_random_option_grade(&item);
}

int SelectLotteryUpgrade(const LotteryUpgradePolicy& policy) {
    const int roll = static_cast<int>(get_rand_int(10000));
    int upgrade = 0;

    if (policy.first_band_probability > roll) {
        upgrade = policy.first_upgrade_base +
                  static_cast<int>(get_rand_int(policy.first_band_roll_range)) /
                      1000;
    } else if (policy.second_band_probability +
                   policy.first_band_probability >
               roll) {
        upgrade = policy.second_upgrade_base +
                  static_cast<int>(get_rand_int(policy.second_band_roll_range)) /
                      1000;
    } else {
        upgrade = policy.third_upgrade_base +
                  static_cast<int>(get_rand_int(policy.third_band_roll_range)) /
                      1000;
    }

    return upgrade < 0x20 ? upgrade : 0;
}

bool NeedsLotteryItemBroadcast(const LotteryUpgradePolicy& policy,
                               const CItem& reward_data,
                               const Inven_Item& reward) {
    if (policy.broadcast_minimum_rarity <= reward_data.get_rarity()) {
        return true;
    }

    const int item_type = GetItemType(reward_data);
    if (IsAvatarItem(reward_data) && item_type >= 0 &&
        item_type < static_cast<int>(sizeof(policy.broadcast_avatar_item_types)) &&
        policy.broadcast_avatar_item_types[item_type] != 0) {
        return true;
    }

    return policy.broadcast_minimum_upgrade <= reward.GetUpgrade();
}

bool BuildLotteryRewardPacket(PacketGuard& packet,
                              CUser& user,
                              int source_slot,
                              int inserted_slot,
                              const Inven_Item& reward,
                              int reported_add_info) {
    packet.clear();
    packet.put_header(1, ENUM_CMDPACKET_USE_LOTTERY_ITEM);
    packet.put_byte(1);
    packet.put_short(source_slot);
    packet.put_short(inserted_slot);
    packet.put_int(reward.item_id_);
    packet.put_int(reported_add_info);
    packet.put_short(reward.avatar_select_);
    packet.put_byte(reward.GetItemAttr());
    packet.put_byte(reward.amplify_option_.getAbilityType());
    packet.put_short(reward.amplify_option_.getAbilityValue());

    if (reward.isAvatarItemType()) {
        const CInventory* const inventory = user.getCurCharacInvenR();
        const WongWork::CAvatarItemMgr* const avatar_manager =
            inventory->GetAvatarItemMgrR();
        const int avatar_key = reward.get_add_info();

        packet.put_int(30);
        packet.put_binary(reinterpret_cast<const char*>(
                              avatar_manager->getJewelSocketData(avatar_key)),
                          30);
        packet.put_int(4);

        const stAvatarExpansionInfo_t* const expansion =
            avatar_manager->GetExpansionInfo(avatar_key);
        if (expansion) {
            packet.put_binary(reinterpret_cast<const char*>(expansion), 4);
        } else {
            stAvatarExpansionInfo_t empty_expansion;
            empty_expansion.init();
            packet.put_binary(reinterpret_cast<const char*>(&empty_expansion),
                              4);
        }
    }

    packet.get()->put_lottery_result_item(reward);
    if (packet.getLastError()) {
        return false;
    }
    packet.finalize(true);
    return packet.is_finallized() && !packet.getLastError();
}

bool BuildLotteryGoldPacket(PacketGuard& packet,
                            int source_slot,
                            int actual_money) {
    packet.clear();
    packet.put_header(1, ENUM_CMDPACKET_USE_LOTTERY_ITEM);
    packet.put_byte(1);
    packet.put_short(source_slot);
    packet.put_short(0);
    packet.put_int(0);
    packet.put_int(actual_money);
    packet.put_short(0);
    packet.put_byte(0);
    packet.put_byte(0);
    packet.put_short(0);
    packet.get()->put_lottery_result_item(g_emptySlot);
    if (packet.getLastError()) {
        return false;
    }
    packet.finalize(true);
    return packet.is_finallized() && !packet.getLastError();
}

}  // namespace

bool lottery_transaction::BuildPreparedRewardResponse(
    PacketGuard& packet, CUser& user, int source_slot, int inserted_slot,
    const Inven_Item& reward, int reported_add_info) {
    return BuildLotteryRewardPacket(packet, user, source_slot, inserted_slot,
                                    reward, reported_add_info);
}

// IDA_EA: 0x868D1EC
// IDA_NAME: _ZN5CUser35send_broadcast_lottery_gold_messageEji
// DEMANGLED: CUser::send_broadcast_lottery_gold_message(unsigned int,int)
void CUser::send_broadcast_lottery_gold_message(unsigned int item_id,
                                                int reward_money) {
    CItem* const item = G_CDataManager()->find_item(item_id);
    if (!item || item->is_stackable() != 1) {
        return;
    }

    const CStackableItem* const stackable =
        static_cast<const CStackableItem*>(item);
    if (stackable->lottery_gold_broadcast_minimum() <= 0 ||
        stackable->lottery_gold_broadcast_minimum() > reward_money) {
        return;
    }

    PacketGuard packet;
    packet.put_header(0, 86);
    packet.put_byte(9);
    packet.put_short(get_unique_id());
    // CLIENT_IDA_EVIDENCE: HandleServerBroadcastNotification subtype 9
    // (0xB5E944) consumes exactly uid:u16 + one i32.  The target reader does
    // not reveal that i32's business meaning; field-evolution ordering keeps
    // the old writer's first i32 (source item id) and removes its second i32.
    packet.put_int(static_cast<int>(item_id));
    packet.finalize(true);
    G_GameWorld()->send_all(packet);
}

// IDA_EA: 0x86733A2 (restored transaction owner; target protocol adds phase)


int CUser::lottery_item(unsigned short phase, int source_slot) {
  tower_quickslot::ScopedInsertContext tower_insert_context(this);
  // The request writer proves only a normalized 0/1 selector.  The
  // dispatcher validates and forwards it; no target business divergence is
  // yet proven, so both values intentionally share this transaction body.
  (void)phase;

  const CInventory* const initial_inventory = getCurCharacInvenR();
  const Inven_Item source =
      initial_inventory->GetInvenSlot(kLotteryInventoryStackable, source_slot);
  const unsigned int source_item_id = static_cast<unsigned int>(source.item_id_);
  if (source_item_id == increase_chance_lottery::kBoxItemId) {
    // Action 117 owns durable, non-repeating rounds. Never fall back to
    // independent generic rolls if its metadata/state cannot be read.
    return increase_chance_lottery::Draw(this, phase, source_slot);
  }
  CItem* const source_data = G_CDataManager()->find_item(source_item_id);
  lottery_diagnostics::Scope diagnostic(source_item_id,
                                        source_data ? GetItemType(*source_data) : -1,
                                        getCurCharacNo(),
                                        source_slot,
                                        IsNkpiScriptPack());
  int traced_reward_item_id = 0;
  // CMD27 error 17 displays DNF12 string 765 (missing lottery materials),
  // including failures after a valid jar and reward were already resolved.
  // Preserve the original error while identifying the rejected stage.
  const auto fail = [&](int error, const char* stage) -> int {
    diagnostic.Stage(stage, error);
    cMyTrace trace("CUser::lottery_item", 0, 0);
    trace("[GAMEPLAY][LOTTERY] char=%d phase=%u slot=%d source=%u type=%d reward=%d stage=%s "
          "error=%d",
          getCurCharacNo(),
          static_cast<unsigned int>(phase),
          source_slot,
          source_item_id,
          source_data ? GetItemType(*source_data) : -1,
          traced_reward_item_id,
          stage,
          error);
    return error;
  };
  if (!source_data || source_data->is_stackable() != 1 || source.get_add_info() < 1) {
    return fail(kLotterySourceNotFound, "source");
  }
  if (source_data->getUsableLevel() > get_charac_level()) {
    return fail(kLotteryCharacterLevelFailure, "level");
  }

  // CStackableItem::set_item registers fees under the complete item id.
  // Truncating to one byte aliases unrelated items and loses real fees.
  const int lottery_cost = G_CDataManager()->find_lottery_use_cost(source_item_id);
  if (lottery_cost < 0 || initial_inventory->get_money() < 0) {
    return fail(kLotteryInvalidReward, "cost-config");
  }
  if (lottery_cost != 0 && initial_inventory->get_money() < lottery_cost) {
    return fail(kLotteryGoldInsufficient, "cost-balance");
  }

  Inven_Item reward;
  G_CDataManager()->get_item_list()->get_lotto_item(source.item_id_,
                                                    reinterpret_cast<char*>(&reward));
  traced_reward_item_id = reward.item_id_;
  diagnostic.Reward(static_cast<uint32_t>(reward.item_id_), reward.get_add_info());

  // DevilContract svc1 (双倍袖珍罐): doubling runs only under the counted
  // contract flow (TryDoubleLottery -> RequestUse).  That flow publishes
  // its grant around this call; without a grant the open stays single.
  const bool double_lottery = cn_devil_contract_effects::DoubleLotteryGrant(this) &&
                              cn_devil_contract_catalog::IsDoubleLotteryItem(source_item_id);

  if (reward.item_id_ == 0 && reward.get_add_info() > 0) {
    const int reward_money = reward.get_add_info() * (double_lottery ? 2 : 1);
    const int money_limit = carry_gold::LimitForUser(
        this, G_CDataManager()->GetMoneyLimitPerLevel(get_charac_level(), get_acc_name()));
    const int64_t resulting_money =
        static_cast<int64_t>(initial_inventory->get_money()) + static_cast<int64_t>(reward_money);
    if (reward_money <= 0 || resulting_money > money_limit) {
      cMyTrace trace("int CUser::lottery_item(unsigned short,int)", 25017, 4);
      trace("lottery_gold_item:m_id(%s), char_no(%d), money(%d)",
            NumberToString(static_cast<unsigned int>(get_acc_id()), 0),
            getCurCharacNo(),
            reward_money);
      return fail(kLotteryMoneyLimitFailure, "gold-limit");
    }

    // Preview the complete inventory identity (including item GUIDs) with
    // a detached parent.  All externally visible effects are journaled and
    // remain unpublished until the response is known to be serializable.
    InventoryMemory snapshot_memory;
    CInventory snapshot;
    snapshot.SetInventoryMemory(&snapshot_memory);
    if (!snapshot.copy_transaction_state(*initial_inventory)) {
      return fail(kLotteryInvalidReward, "gold-snapshot");
    }

    InventoryMemory preview_memory;
    CInventory preview;
    preview.SetInventoryMemory(&preview_memory);
    if (!preview.copy_transaction_state(snapshot)) {
      return fail(kLotteryInvalidReward, "gold-preview");
    }
    preview.set_parent(0);
    lottery_transaction::InventoryEffectJournal effect_journal;
    if (!lottery_transaction::PreviewDeleteInventoryItem(
            preview,
            static_cast<INVEN_TYPE>(kLotteryInventoryStackable),
            source_slot,
            1,
            static_cast<eItemDelReason>(kLotteryDeleteReason),
            effect_journal)) {
      return fail(kLotterySourceDeleteFailure, "gold-source-delete");
    }

    preview.set_money(static_cast<unsigned int>(resulting_money));
    effect_journal.RecordMoneyAdd(static_cast<unsigned int>(resulting_money),
                                  static_cast<unsigned int>(reward_money),
                                  kLotteryMoneyAddReason);

    PacketGuard success_response;
    if (!BuildLotteryGoldPacket(success_response, source_slot, reward_money) ||
        !effect_journal.Prepare(*this)) {
      return fail(kLotteryMoneyLimitFailure, "gold-response-or-effects");
    }

    CInventory* const inventory = getCurCharacInvenW();
    if (!inventory->commit_transaction_state(snapshot, preview)) {
      return fail(kLotterySourceDeleteFailure, "gold-commit");
    }
    diagnostic.Committed();
    effect_journal.Publish(*this);
    Send(success_response);
    send_broadcast_lottery_gold_message(source_item_id, reward_money);
    diagnostic.Stage("gold-success", 0);
    return 0;
  }

  CItem* const reward_data = G_CDataManager()->find_item(reward.item_id_);
  if (!reward_data || reward.item_id_ == 0 || reward.item_id_ == -1) {
    return fail(kLotteryInvalidReward, "reward-resolve");
  }

  if (GetItemType(*source_data) == 13 && reward.item_category_ == kLotteryInventoryStackable &&
      GetItemType(*reward_data) != 11) {
    reward.SetUpgrade(SelectLotteryUpgrade(G_CDataManager()->get_lottery_upgrade_policy()));
  }

  // Avatar and creature managers own persisted child state outside the
  // inventory transaction image.  Reject those rewards until those owners
  // expose their own detached preview and effect-journal contract.
  if (IsAvatarItem(*reward_data) || IsCreatureItem(*reward_data) || reward.isAvatarItemType() ||
      reward.IsCreatureItemType()) {
    return fail(kLotteryInvalidReward, "reward-child-owner");
  }

  if (source_item_id == kLotteryFourBox) {
    const unsigned int monitored_items[] = {
        2670493u,
        2670494u,
        2670495u,
        2670496u,
    };
    for (unsigned int index = 0; index != sizeof(monitored_items) / sizeof(monitored_items[0]);
         ++index) {
      Inven_Item monitored;
      getCurCharacInvenW()->GetInvenData(static_cast<int>(monitored_items[index]), monitored);
      if (monitored.get_add_info() > 9) {
        return fail(kLotteryCapacityFailure, "fourbox-capacity");
      }
    }
  }

  if (IsRandomOptionItem(*reward_data) &&
      GlobalData::g_randomOptionHandle->give_option(
          static_cast<unsigned long>(reward.item_id_),
          static_cast<ENUM_RARITY>(reward_data->get_rarity()),
          reward_data->getUsableLevel(),
          reward_data->getItemGroupName(),
          GetRandomOptionGrade(*reward_data),
          &reward.chronicle_random_option_.random_option_) != 1) {
    return fail(kLotteryInvalidReward, "random-option");
  }

  InventoryMemory snapshot_memory;
  CInventory snapshot;
  snapshot.SetInventoryMemory(&snapshot_memory);
  if (!snapshot.copy_transaction_state(*initial_inventory)) {
    return fail(kLotteryInvalidReward, "item-snapshot");
  }

  InventoryMemory preview_memory;
  CInventory preview;
  preview.SetInventoryMemory(&preview_memory);
  if (!preview.copy_transaction_state(snapshot)) {
    return fail(kLotteryInvalidReward, "item-preview");
  }
  preview.set_parent(0);
  lottery_transaction::InventoryEffectJournal effect_journal;

  const bool delete_after_reward = source_item_id == kLotteryDelayedDeleteBox;
  if (!delete_after_reward && !lottery_transaction::PreviewDeleteInventoryItem(
                                  preview,
                                  static_cast<INVEN_TYPE>(kLotteryInventoryStackable),
                                  source_slot,
                                  1,
                                  static_cast<eItemDelReason>(kLotteryDeleteReason),
                                  effect_journal)) {
    return fail(kLotterySourceDeleteFailure, "source-delete-before-reward");
  }
  const int inserted_slot = lottery_transaction::PreviewInsertInventoryItem(
      preview, reward, static_cast<eItemAddReason>(kLotteryAddReason), effect_journal);
  if (inserted_slot < 0) {
    return fail(kLotteryCapacityFailure, "reward-insert");
  }
  // The doubled copy re-runs the same insert: stackable rewards merge into
  // the existing stack, equipment takes a second slot.  A full inventory
  // degrades to the ordinary single reward instead of failing the open.
  int doubled_slot = -1;
  if (double_lottery) {
    doubled_slot = lottery_transaction::PreviewInsertInventoryItem(
        preview, reward, static_cast<eItemAddReason>(kLotteryAddReason), effect_journal);
  }
  if (delete_after_reward && !lottery_transaction::PreviewDeleteInventoryItem(
                                 preview,
                                 static_cast<INVEN_TYPE>(kLotteryInventoryStackable),
                                 source_slot,
                                 1,
                                 static_cast<eItemDelReason>(kLotteryDeleteReason),
                                 effect_journal)) {
    return fail(kLotterySourceDeleteFailure, "source-delete-after-reward");
  }

  if (lottery_cost != 0) {
    const int before_money = preview.get_money();
    if (before_money < lottery_cost) {
      return fail(kLotteryGoldInsufficient, "preview-cost-balance");
    }
    int resulting_money = before_money - lottery_cost;
    const int money_limit = carry_gold::LimitForUser(
        this, G_CDataManager()->GetMoneyLimitPerLevel(get_charac_level(), get_acc_name()));
    if (money_limit < 0) {
      return fail(kLotteryInvalidReward, "preview-money-limit");
    }
    if (resulting_money > money_limit) {
      resulting_money = money_limit;
    }
    const int actual_used_money = before_money - resulting_money;
    preview.set_money(static_cast<unsigned int>(resulting_money));
    effect_journal.RecordMoneySubtract(static_cast<unsigned int>(resulting_money),
                                       static_cast<unsigned int>(actual_used_money),
                                       static_cast<unsigned int>(lottery_cost),
                                       kLotteryMoneySubReason);
  }

  const int reported_add_info = reward.get_add_info();
  int sell_price = 0;
  G_Store()->GetSellItemPrice(reward, reward_data, reward.avatar_select_, false, sell_price);
  if (sell_price < 0) {
    return fail(kLotteryInvalidReward, "reward-sell-price");
  }

  PacketGuard success_response;
  if (!BuildLotteryRewardPacket(
          success_response, *this, source_slot, inserted_slot, reward, reported_add_info)) {
    return fail(kLotteryInvalidReward, "reward-response");
  }

  PacketGuard money_response;
  if (lottery_cost != 0) {
    money_response.clear();
    money_response.put_header(ENUM_PACKETCLASS_NOTIPACKET, ENUM_NOTIPACKET_UPDATE_ITEM_LIST);
    money_response.put_byte(0);
    money_response.put_short(1);
    if (!preview.MakeItemPacket(
            static_cast<INVEN_TYPE>(kLotteryInventoryStackable), 0, money_response) ||
        money_response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
      return fail(kLotteryInvalidReward, "money-response-build");
    }
    if (money_response.finalize(true) == 0 || !money_response.is_finallized() ||
        money_response.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
      return fail(kLotteryInvalidReward, "money-response-finalize");
    }
  }

  if (!effect_journal.Prepare(*this)) {
    return fail(kLotteryInvalidReward, "prepare-effects");
  }
  CInventory* const inventory = getCurCharacInvenW();
  if (!inventory->commit_transaction_state(snapshot, preview)) {
    return fail(kLotterySourceDeleteFailure, "commit");
  }
  diagnostic.Committed();
  effect_journal.Publish(*this);

  GetInstanceValueStatistic()->AddValueStatistic(
      static_cast<VALUE_STATISTIC_FIELD>(kLotteryValueStatisticField),
      this,
      static_cast<unsigned int>(sell_price));

  if (IsOldLotteryItem(source_item_id) != 0) {
    APSystem::CUserProc::ClearActionAndSendtoUser(
        this, static_cast<APSystem::_ActionGroupIndex>(4), 0, static_cast<ENUM_PACKETCLASS>(0));
  }

  if (lottery_cost != 0) {
    Send(money_response);
  }

  Send(success_response);

  if (doubled_slot >= 0) {
    // The reward response describes only the first inserted slot.  Push
    // the doubled copy's slot (or the merged stack's new quantity) so
    // the client inventory matches the committed state.
    SendUpdateItem(
        static_cast<CUser::eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(0), doubled_slot);
  }

  if (reward.GetUpgrade() != 0) {
    history_log().UpgradeItem(reward.item_id_, 0, reward.GetUpgrade(), true);
  }

  if (source_data->is_stackable() == 1 && GetItemType(*source_data) == 13 &&
      NeedsLotteryItemBroadcast(
          G_CDataManager()->get_lottery_upgrade_policy(), *reward_data, reward) &&
      getMoveSpace() != 1 && !IsRandomOptionItem(*reward_data)) {
    PacketGuard broadcast;
    broadcast.put_header(0, 86);
    broadcast.put_byte(2);
    broadcast.put_byte(1);
    broadcast.put_short(get_unique_id());
    broadcast.put_int(reward.item_id_);
    broadcast.put_byte(reward.GetUpgrade());
    broadcast.finalize(true);
    G_GameWorld()->send_all(broadcast);
  }

  diagnostic.Stage("item-success", 0);
  return 0;
}


