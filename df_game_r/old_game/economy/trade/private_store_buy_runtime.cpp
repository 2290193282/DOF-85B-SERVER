#include "common/types/compiler_symbol.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/trade/private_store_persistence_submission.h"
#include "common/config.h"

#include <cstring>

#include "common/manager/history_log_abi.h"
#include "old_game/economy/inventory/item.h"
#include "common/manager/rdar_string_manager_abi.h"
#include "common/manager/statistics_runtime.h"
#include "infra/log/format/trace.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/db/avatar_aura/db_avatar_change_owner.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "infra/network/packet/PacketEnum.h"
#include "common/manager/os_api.h"

// IDA_EA: 0x80CB0E8
// IDA_NAME: _Z14G_CDataManagerv
// DEMANGLED: G_CDataManager(void)
CDataManager* G_CDataManager();

// IDA_EA: 0x80CA15C
// IDA_NAME: _Z12get_rand_inti
// DEMANGLED: get_rand_int(int)
unsigned int get_rand_int(int limit);

// IDA_EA: 0x84F525A
// IDA_NAME: _Z26IsTradeLimitAttachTypeItemRK10Inven_Item
// DEMANGLED: IsTradeLimitAttachTypeItem(Inven_Item const&)
int IsTradeLimitAttachTypeItem(const Inven_Item* item)
    __asm__(DNF_COMPILER_SYMBOL("_Z26IsTradeLimitAttachTypeItemRK10Inven_Item"));

// IDA_EA: 0x84F5290
// IDA_NAME: _Z23DecreaseTradeLimitCountR10Inven_Item
// DEMANGLED: DecreaseTradeLimitCount(Inven_Item &)
int DecreaseTradeLimitCount(Inven_Item* item)
    __asm__(DNF_COMPILER_SYMBOL("_Z23DecreaseTradeLimitCountR10Inven_Item"));

namespace private_store {

namespace {

// CMD82 is a four-owner transition: buyer inventory, seller proceeds, the
// store slot and the DB work that makes the store/mail durable.  This object
// builds detached desired images first.  Commit is the first live mutation;
// a rejected persistence batch restores every live image before returning.
class PrivateStorePurchaseTransaction {
public:
    PrivateStorePurchaseTransaction(CPrivateStore* store_value,
                                    int store_slot_value,
                                    const Inven_Item& purchased_item_value,
                                    int requested_count_value,
                                    int money_value,
                                    int commission_value)
        : store_(store_value),
          store_slot_(store_slot_value),
          purchased_item_(purchased_item_value),
          requested_count_(requested_count_value),
          money_(money_value),
          commission_(commission_value),
          seller_money_(money_value - commission_value),
          seller_(0),
          buyer_(0),
          buyer_expected_(),
          buyer_desired_(),
          buyer_expected_memory_(),
          buyer_desired_memory_(),
          seller_expected_(),
          seller_desired_(),
          seller_expected_memory_(),
          seller_desired_memory_(),
          buyer_effects_(),
          seller_effects_(),
          persistence_(),
          inventory_slot_(-1),
          resulting_count_(0),
          remaining_store_count_(0),
          prepared_(false),
          live_mutated_(false),
          submitted_(false),
          published_(false) {
        buyer_expected_.SetInventoryMemory(&buyer_expected_memory_);
        buyer_desired_.SetInventoryMemory(&buyer_desired_memory_);
        seller_expected_.SetInventoryMemory(&seller_expected_memory_);
        seller_desired_.SetInventoryMemory(&seller_desired_memory_);
        std::memset(expected_store_items_, 0, sizeof(expected_store_items_));
        std::memset(desired_store_items_, 0, sizeof(desired_store_items_));
        std::memset(mail_title_, 0, sizeof(mail_title_));
        std::memset(mail_text_, 0, sizeof(mail_text_));
    }

    ~PrivateStorePurchaseTransaction() {
        if (live_mutated_ && !submitted_) {
            Rollback();
        }
    }

    bool Prepare(CItem* data_item) {
        if (prepared_ || !store_ || !data_item || store_slot_ < 0 ||
            store_slot_ >= 14 || store_->items.size() < 14u ||
            store_->state != 2 || !store_->seller || !store_->buyer ||
            store_->seller == store_->buyer || requested_count_ <= 0 ||
            money_ <= 0 || commission_ < 0 || commission_ >= money_ ||
            seller_money_ <= 0 || purchased_item_.item_id_ <= 1 ||
            purchased_item_.isAvatarItemType() ||
            purchased_item_.IsCreatureItemType()) {
            return false;
        }

        seller_ = store_->seller;
        buyer_ = store_->buyer;
        CUser* const seller = seller_;
        CUser* const buyer = buyer_;
        if (seller->get_state() <= 2 || buyer->get_state() <= 2 ||
            !seller->getCurCharacR() || !buyer->getCurCharacR() ||
            !seller->getCurCharacInvenR() ||
            !seller->getCurCharacInvenW() ||
            !buyer->getCurCharacInvenR() ||
            !buyer->getCurCharacInvenW() ||
            seller->isLocked4DataLoad() || buyer->isLocked4DataLoad()) {
            return false;
        }

        std::memcpy(expected_store_items_,
                    &store_->items[0],
                    sizeof(expected_store_items_));
        std::memcpy(desired_store_items_,
                    expected_store_items_,
                    sizeof(desired_store_items_));
        PrivateStoreItem& source = expected_store_items_[store_slot_];
        if (source.GetState() != 3 ||
            source.item.getKey() != purchased_item_.getKey()) {
            return false;
        }
        if (data_item->is_stackable()) {
            if (source.item.get_add_info() < requested_count_ ||
                purchased_item_.get_add_info() != requested_count_) {
                return false;
            }
        } else if (requested_count_ != source.item.get_add_info()) {
            return false;
        }

        if (!buyer_expected_.copy_transaction_state(
                *buyer->getCurCharacInvenR()) ||
            !buyer_desired_.copy_transaction_state(buyer_expected_)) {
            return false;
        }
        buyer_desired_.set_parent(0);
        inventory_slot_ = buyer_desired_.insertItemIntoInventory(
            purchased_item_, static_cast<eItemAddReason>(2), false, true);
        if (inventory_slot_ < 0 ||
            buyer_desired_.CheckValidSlot(
                static_cast<INVEN_TYPE>(1), inventory_slot_) != 1 ||
            buyer_desired_.use_money(
                money_, static_cast<eMoneySubReason>(14), false) != 1) {
            return false;
        }
        const Inven_Item inserted = buyer_desired_.GetInvenSlot(
            static_cast<INVEN_TYPE>(1), inventory_slot_);
        if (inserted.getKey() != purchased_item_.getKey()) {
            return false;
        }
        resulting_count_ = inserted.isEquipableItemType()
            ? 1
            : inserted.get_add_info();
        buyer_effects_.RecordMoneySubtract(
            static_cast<unsigned int>(buyer_desired_.get_money()),
            static_cast<unsigned int>(money_),
            static_cast<unsigned int>(money_),
            static_cast<int>(eMoneySubReason(14)));

        PrivateStoreItem& desired_store_item =
            desired_store_items_[store_slot_];
        if (!data_item->is_stackable() ||
            source.item.get_add_info() == requested_count_) {
            desired_store_item.Reset();
            remaining_store_count_ = 0;
        } else {
            remaining_store_count_ =
                source.item.get_add_info() - requested_count_;
            if (remaining_store_count_ <= 0) {
                return false;
            }
            desired_store_item.item.set_add_info(remaining_store_count_);
        }

        if (!store_->isDollCreated()) {
            if (!seller_expected_.copy_transaction_state(
                    *seller->getCurCharacInvenR()) ||
                !seller_desired_.copy_transaction_state(seller_expected_)) {
                return false;
            }
            seller_desired_.set_parent(0);
            if (seller_desired_.gain_money(
                    seller_money_, static_cast<eMoneyAddReason>(11),
                    false, 0) != seller_money_) {
                return false;
            }
            seller_effects_.RecordMoneyAdd(
                static_cast<unsigned int>(seller_desired_.get_money()),
                static_cast<unsigned int>(seller_money_),
                static_cast<int>(eMoneyAddReason(11)));
        }

        if (!persistence_.PrepareStoreSave(
                seller, desired_store_items_, 14u,
                store_->isDollCreated() != 0)) {
            return false;
        }
        if (store_->isDollCreated() &&
            !PrepareSellerMoneyMail(data_item)) {
            return false;
        }
        if (!buyer_effects_.Prepare(*buyer) ||
            (!store_->isDollCreated() &&
             !seller_effects_.Prepare(*seller))) {
            return false;
        }

        prepared_ = true;
        return true;
    }

    bool Commit() {
        if (!prepared_ || live_mutated_ || !store_ ||
            store_->items.size() < 14u || store_->state != 2 ||
            store_->seller != seller_ || store_->buyer != buyer_ ||
            std::memcmp(&store_->items[0],
                        expected_store_items_,
                        sizeof(expected_store_items_)) != 0) {
            return false;
        }

        CInventory* const buyer_inventory =
            buyer_->getCurCharacInvenW();
        if (!buyer_inventory ||
            !buyer_inventory->commit_transaction_state(
                buyer_expected_, buyer_desired_)) {
            return false;
        }
        if (!store_->isDollCreated()) {
            CInventory* const seller_inventory =
                seller_->getCurCharacInvenW();
            if (!seller_inventory ||
                !seller_inventory->commit_transaction_state(
                    seller_expected_, seller_desired_)) {
                (void)buyer_inventory->commit_transaction_state(
                    buyer_desired_, buyer_expected_);
                return false;
            }
        }

        std::memcpy(&store_->items[0],
                    desired_store_items_,
                    sizeof(desired_store_items_));
        live_mutated_ = true;
        if (!persistence_.Submit()) {
            Rollback();
            return false;
        }
        submitted_ = true;
        return true;
    }

    void Publish() {
        if (!submitted_ || published_ || !store_ || !seller_ || !buyer_ ||
            store_->seller != seller_ || store_->buyer != buyer_) {
            return;
        }
        CUser* const seller = seller_;
        CUser* const buyer = buyer_;
        buyer_effects_.Publish(*buyer);
        if (!store_->isDollCreated()) {
            seller_effects_.Publish(*seller);
        }

        const int transferred_count = purchased_item_.isEquipableItemType()
            ? 1
            : requested_count_;
        buyer->history_log().PrivateStoreItemAdd(
            static_cast<INVEN_TYPE>(1), purchased_item_, resulting_count_,
            transferred_count, static_cast<eItemAddReason>(17),
            seller->getCurCharacName(), buyer->getCurCharacName());
        seller->history_log().PrivateStoreItemDel(
            static_cast<INVEN_TYPE>(1), purchased_item_,
            remaining_store_count_, transferred_count,
            static_cast<eItemDelReason>(22), seller->getCurCharacName(),
            buyer->getCurCharacName());

        char buyer_ip[16] = {};
        seller->getHades()->GetIP(buyer_ip);
        buyer->getAcccountHackInfo()->sendGold(
            0, static_cast<unsigned int>(seller->get_acc_id()),
            static_cast<unsigned int>(money_),
            static_cast<unsigned int>(buyer->getCurCharacInvenR()->get_money()),
            1, buyer_ip);
        HistoryLog::WriteBuyItem(buyer->history_stream(),
                                 purchased_item_.getKey(),
                                 purchased_item_.get_add_info());
        HistoryLog::WriteSellItem(seller->history_stream(),
                                  purchased_item_.getKey(),
                                  purchased_item_.get_add_info());
        published_ = true;
    }

    int inventory_slot() const { return inventory_slot_; }
    int resulting_count() const { return resulting_count_; }

private:
    bool PrepareSellerMoneyMail(CItem* data_item) {
        const char* const title_format =
            g_scriptStringManager_.findString(
                4, "game_server_msg_183", 0);
        const char* const text_format =
            g_scriptStringManager_.findString(
                4,
                data_item->is_stackable()
                    ? "game_server_msg_185"
                    : "game_server_msg_184",
                0);
        const char* const item_name = data_item->GetItemName();
        if (!title_format || !text_format || !item_name) {
            return false;
        }
        std::strncpy(mail_title_, title_format, sizeof(mail_title_) - 1u);
        const int text_result = data_item->is_stackable()
            ? OS_API::snprintf(
                  mail_text_, sizeof(mail_text_) - 1u, text_format,
                  item_name, requested_count_, money_, commission_,
                  item_name, seller_money_)
            : OS_API::snprintf(
                  mail_text_, sizeof(mail_text_) - 1u, text_format,
                  item_name, money_, commission_, item_name, seller_money_);
        if (text_result < 0) {
            return false;
        }
        mail_text_[sizeof(mail_text_) - 1u] = '\0';
        Inven_Item empty_mail_item;
        std::memset(&empty_mail_item, 0, sizeof(empty_mail_item));
        return persistence_.PrepareMoneyMail(
            mail_title_, empty_mail_item,
            static_cast<unsigned int>(seller_money_),
            static_cast<unsigned int>(seller_->getCurCharacNo()),
            mail_text_, static_cast<int>(std::strlen(mail_text_)),
            static_cast<ENUM_SERVER_GROUP>(
                seller_->GetServerGroup()));
    }

    void Rollback() {
        if (!live_mutated_ || !store_ || !seller_ || !buyer_) {
            return;
        }
        std::memcpy(&store_->items[0],
                    expected_store_items_,
                    sizeof(expected_store_items_));
        if (!store_->isDollCreated()) {
            (void)seller_->getCurCharacInvenW()
                ->commit_transaction_state(seller_desired_,
                                           seller_expected_);
        }
        (void)buyer_->getCurCharacInvenW()
            ->commit_transaction_state(buyer_desired_, buyer_expected_);
        live_mutated_ = false;
    }

    CPrivateStore* store_;
    int store_slot_;
    Inven_Item purchased_item_;
    int requested_count_;
    int money_;
    int commission_;
    int seller_money_;
    CUser* seller_;
    CUser* buyer_;
    CInventory buyer_expected_;
    CInventory buyer_desired_;
    InventoryMemory buyer_expected_memory_;
    InventoryMemory buyer_desired_memory_;
    CInventory seller_expected_;
    CInventory seller_desired_;
    InventoryMemory seller_expected_memory_;
    InventoryMemory seller_desired_memory_;
    PrivateStoreItem expected_store_items_[14];
    PrivateStoreItem desired_store_items_[14];
    lottery_transaction::InventoryEffectJournal buyer_effects_;
    lottery_transaction::InventoryEffectJournal seller_effects_;
    PrivateStorePersistenceBatch persistence_;
    char mail_title_[21];
    char mail_text_[256];
    int inventory_slot_;
    int resulting_count_;
    int remaining_store_count_;
    bool prepared_;
    bool live_mutated_;
    bool submitted_;
    bool published_;
};

}  // namespace

// IDA_EA: 0x85C7E74
// IDA_NAME: _ZN13private_store13CPrivateStore19BuyPrivateStoreItemEii
// DEMANGLED: private_store::CPrivateStore::BuyPrivateStoreItem(int,int)
int CPrivateStore::BuyPrivateStoreItem(int slot, int requested_count) {
    error_handler.Set(buyer, 1, ENUM_CMDPACKET_BUY_PRIVATE_STORE_ITEM);
    if (!buyer) return 0;
    if (!manager) {
        error_handler.Do(58);
        return 0;
    }
    if (!IsExistBuyerList(buyer)) {
        error_handler.Do(21);
        return 0;
    }
    if (!buyer->getCurCharacR()) {
        error_handler.Do(1);
        return 0;
    }
    if (slot < 0 || slot >= 14) {
        error_handler.Do(57);
        return 0;
    }
    if (manager->IsBusyPrivateStore(buyer)) {
        error_handler.Do(60);
        return 0;
    }

    PrivateStoreItem& store_item = items[slot];
    CItem* const item =
        G_CDataManager()->find_item(store_item.item.getKey());
    if (!item) {
        error_handler.Do(17);
        return 0;
    }
    const int attach_type = item->GetAttachType();
    if (attach_type == 3) {
        if (store_item.item.seal_or_state_ != 1) {
            error_handler.Do(17);
            return 0;
        }
    } else if (attach_type != 0) {
        if (attach_type == 7) {
            if (!store_item.item.GetTradeLimitCount()) return 0;
        } else {
            error_handler.Do(17);
            return 0;
        }
    }
    if (IsCreatureItemType(store_item.item.item_category_)) {
        error_handler.Do(17);
        return 0;
    }

    int money = 0;
    unsigned int first_value = 0;
    unsigned int second_value = 0;
    if (GetItemPrice(item, store_item, requested_count, money, first_value,
                     second_value) != 1 ||
        IsPossibleDeal(money) != 1) {
        return 0;
    }
    if (!buyer->GetReliablePerson() &&
        !buyer->IsAvailableCurCharacTradeGoldDaily(
            static_cast<unsigned int>(money))) {
        error_handler.Do(70);
        return 0;
    }

    Inven_Item purchased_item;
    // This is an ownership transfer, not a gameplay clone.  setCopy omits the
    // ten-byte GUID, so retain the complete listed item identity.
    std::memcpy(&purchased_item,
                &store_item.item,
                sizeof(purchased_item));
    if (item->is_stackable()) {
        // A partial stack purchase transfers exactly the requested quantity;
        // the store's detached desired image subtracts the same quantity.
        purchased_item.set_add_info(requested_count);
    }
    const bool trade_limit_changed =
        IsTradeLimitAttachTypeItem(&purchased_item) != 0;
    if (trade_limit_changed && !DecreaseTradeLimitCount(&purchased_item)) {
        error_handler.Do(17);
        return 0;
    }

    const int commission = static_cast<int>(
        static_cast<long long>(money) * GetCommissionPercent() / 100);
    PrivateStorePurchaseTransaction transaction(
        this, slot, purchased_item, requested_count, money, commission);
    if (!transaction.Prepare(item) || !transaction.Commit()) {
        error_handler.Do(4);
        return 0;
    }
    transaction.Publish();
    if (trade_limit_changed) {
        seller->history_log().ChangeItemLimitCount(
            -1, -1, purchased_item.getKey(), -1, 1);
    }

    const int inventory_slot = transaction.inventory_slot();
    const int item_count = transaction.resulting_count();
    seller->UpdateData();
    buyer->UpdateData();

    CPacketBufPrivate packet;
    if (packet.MakeNotipacketPrivateStoreItem(slot, requested_count) == 1) {
        SendUsers(&packet, 0, 0);
    }
    if (packet.MakeNotipacketBuyPrivateStoreItem(
            seller, purchased_item.getKey(), slot,
            purchased_item.get_add_info(), buyer->getCurCharacName(), money,
            commission) == 1) {
        seller->Send(packet);
    }
    packet.MakeCmdpacketBuyPrivateStoreItem(
        buyer, purchased_item, static_cast<int>(second_value),
        static_cast<int>(first_value), inventory_slot,
        purchased_item.get_add_info());
    buyer->Send(packet);

    const int low_rarity_non_avatar =
        item->vtable_->is_avatar_item(item) != true && item->get_rarity() <= 1;
    buyer->IncrementTradeGold(static_cast<unsigned int>(money),
                               low_rarity_non_avatar);

    const unsigned short used_fatigue = static_cast<unsigned short>(
        buyer->getCurCharacUsedFatigue());
    const int random_ratio = static_cast<int>(get_rand_int(25));
    const int random_fatigue = static_cast<int>(get_rand_int(20));
    const int buyer_money = buyer->getCurCharacInvenR()->get_money();
    if (static_cast<double>(money) >
        static_cast<double>(money + buyer_money) *
            (static_cast<double>(random_ratio) * 0.01 + 0.7)) {
        const unsigned int seller_account =
            static_cast<unsigned int>(seller->get_acc_id());
        const unsigned int buyer_etc = static_cast<unsigned int>(
            buyer->SetETC(704, seller_account));
        buyer->getHackAnalyzer()->addServerHackCnt(
            buyer, static_cast<WongWork::ENUM_HACKTYPE>(0x2c0), 1,
            buyer_etc, 0);
        if (used_fatigue >= random_fatigue + 120) {
            const unsigned int fatigue_etc = static_cast<unsigned int>(
                buyer->SetETC(701, seller_account));
            buyer->getHackAnalyzer()->addServerHackCnt(
                buyer, static_cast<WongWork::ENUM_HACKTYPE>(0x2bd), 1,
                fatigue_etc, 0);
        }
        const unsigned int buyer_account =
            static_cast<unsigned int>(buyer->get_acc_id());
        const unsigned int seller_etc = static_cast<unsigned int>(
            seller->SetETC(705, buyer_account));
        seller->getHackAnalyzer()->addServerHackCnt(
            seller, static_cast<WongWork::ENUM_HACKTYPE>(0x2c1), 1,
            seller_etc, 0);
    }

    GetInstanceValueStatistic()->AddValueStatistic(
        static_cast<VALUE_STATISTIC_FIELD>(18), seller,
        static_cast<unsigned int>(commission));
    GetInstanceCirculationStatistic()->AddCirculationStatistic(
        static_cast<CIRCULATION_STATISTIC_FIELD>(21), seller,
        static_cast<unsigned int>(commission));
    return 1;
}

// IDA_EA: 0x85C924C
// IDA_NAME: _ZN13private_store13CPrivateStore7BuyItemEiR10Inven_ItemiiiRi
// DEMANGLED: private_store::CPrivateStore::BuyItem(int,Inven_Item &,int,int,int,int &)
int CPrivateStore::BuyItem(int /*slot*/,
                           Inven_Item& item,
                           int money,
                           int /*first_value*/,
                           int /*second_value*/,
                           int& item_count) {
    cMyTrace trace(
        "int private_store::CPrivateStore::BuyItem(int, Inven_Item&, int, int, int, int&)",
        2659, 0);
    trace("PrivateStore buy seller_charac_name(%s), buyer_charac_name(%s), item_id(%d), add_info(%d), upgrade(%d), reseal_count(%d), sell_price(%d)",
          seller->getCurCharacName(), buyer->getCurCharacName(),
          item.getKey(), item.get_add_info(), item.GetUpgrade(),
          item.GetReSealCount(), money);

    if (!buyer || !seller || money <= 0 || item.isAvatarItemType() ||
        item.IsCreatureItemType() || !buyer->getCurCharacInvenR() ||
        !buyer->getCurCharacInvenW()) {
        return -1;
    }
    CInventory expected;
    CInventory desired;
    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    expected.SetInventoryMemory(&expected_memory);
    desired.SetInventoryMemory(&desired_memory);
    if (!expected.copy_transaction_state(*buyer->getCurCharacInvenR()) ||
        !desired.copy_transaction_state(expected)) {
        return -1;
    }
    desired.set_parent(0);
    const int inserted_slot = desired.insertItemIntoInventory(
        item, static_cast<eItemAddReason>(2), false, true);
    if (inserted_slot < 0 ||
        desired.use_money(
            money, static_cast<eMoneySubReason>(14), false) != 1) {
        return -1;
    }
    const Inven_Item inserted = desired.GetInvenSlot(
        static_cast<INVEN_TYPE>(1), inserted_slot);
    if (inserted.getKey() != item.getKey()) {
        return -1;
    }
    item_count = item.isEquipableItemType() ? 1 : inserted.get_add_info();
    lottery_transaction::InventoryEffectJournal effects;
    effects.RecordMoneySubtract(
        static_cast<unsigned int>(desired.get_money()),
        static_cast<unsigned int>(money),
        static_cast<unsigned int>(money),
        static_cast<int>(eMoneySubReason(14)));
    if (!effects.Prepare(*buyer) ||
        !buyer->getCurCharacInvenW()->commit_transaction_state(
            expected, desired)) {
        return -1;
    }
    effects.Publish(*buyer);

    const int source_count = item.isEquipableItemType()
        ? 1
        : item.get_add_info();
    buyer->history_log().PrivateStoreItemAdd(
        static_cast<INVEN_TYPE>(1), item, item_count, source_count,
        static_cast<eItemAddReason>(17), seller->getCurCharacName(),
        buyer->getCurCharacName());

    char buyer_ip[16] = {};
    seller->getHades()->GetIP(buyer_ip);
    buyer->getAcccountHackInfo()->sendGold(
        0,
        static_cast<unsigned int>(seller->get_acc_id()),
        static_cast<unsigned int>(money),
        static_cast<unsigned int>(buyer->getCurCharacInvenR()->get_money()), 1,
        buyer_ip);
    HistoryLog::WriteBuyItem(buyer->history_stream(),
                             item.getKey(), item.get_add_info());
    return inserted_slot;
}

// IDA_EA: 0x85C97E2
// IDA_NAME: _ZN13private_store13CPrivateStore8SellItemEiR10Inven_Itemiiii
// DEMANGLED: private_store::CPrivateStore::SellItem(int,Inven_Item &,int,int,int,int)
int CPrivateStore::SellItem(int /*slot*/,
                            Inven_Item& item,
                            int money,
                            int commission,
                            int item_count,
                            int original_item_count) {
    const int seller_money = money - commission;
    if (!seller || !buyer || seller_money <= 0 || commission < 0 ||
        commission >= money || !seller->getCurCharacInvenR() ||
        !seller->getCurCharacInvenW() || seller->CheckMoney(money) != 1) {
        return 0;
    }
    const int previous_count = item.isEquipableItemType()
                                   ? 0
                                   : original_item_count - item_count;
    if (item.isEquipableItemType()) item_count = 1;

    if (isDollCreated()) {
        char title[21] = {};
        char text[256] = {};
        CItem* const data_item =
            G_CDataManager()->find_item(item.getKey());
        if (!data_item) {
            return 0;
        }
        const char* const title_format =
            g_scriptStringManager_.findString(
                4, "game_server_msg_183", 0);
        const char* const text_format =
            g_scriptStringManager_.findString(
                4,
                data_item->is_stackable()
                    ? "game_server_msg_185"
                    : "game_server_msg_184",
                0);
        const char* const item_name = data_item->GetItemName();
        if (!title_format || !text_format || !item_name) {
            return 0;
        }
        std::strncpy(title, title_format, sizeof(title) - 1u);
        int text_result = -1;
        if (data_item->is_stackable() == 1) {
            text_result = OS_API::snprintf(
                text, sizeof(text) - 1u, text_format,
                item_name, item_count, money, commission,
                item_name, seller_money);
        } else {
            text_result = OS_API::snprintf(
                text, sizeof(text) - 1u, text_format,
                item_name, money, commission,
                item_name, seller_money);
        }
        if (text_result < 0) {
            return 0;
        }
        Inven_Item mail_item;
        std::memset(&mail_item, 0, sizeof(mail_item));
        PrivateStorePersistenceBatch mail_submission;
        if (!mail_submission.PrepareMoneyMail(
                title, mail_item,
                static_cast<unsigned int>(seller_money),
                static_cast<unsigned int>(seller->getCurCharacNo()), text,
                static_cast<int>(std::strlen(text)),
                static_cast<ENUM_SERVER_GROUP>(seller->GetServerGroup())) ||
            !mail_submission.Submit()) {
            return 0;
        }
    } else {
        CInventory expected;
        CInventory desired;
        InventoryMemory expected_memory;
        InventoryMemory desired_memory;
        expected.SetInventoryMemory(&expected_memory);
        desired.SetInventoryMemory(&desired_memory);
        if (!expected.copy_transaction_state(
                *seller->getCurCharacInvenR()) ||
            !desired.copy_transaction_state(expected)) {
            return 0;
        }
        desired.set_parent(0);
        if (desired.gain_money(
                seller_money, static_cast<eMoneyAddReason>(11),
                false, 0) != seller_money) {
            return 0;
        }
        lottery_transaction::InventoryEffectJournal effects;
        effects.RecordMoneyAdd(
            static_cast<unsigned int>(desired.get_money()),
            static_cast<unsigned int>(seller_money),
            static_cast<int>(eMoneyAddReason(11)));
        if (!effects.Prepare(*seller) ||
            !seller->getCurCharacInvenW()->commit_transaction_state(
                expected, desired)) {
            return 0;
        }
        effects.Publish(*seller);
    }
    seller->history_log().PrivateStoreItemDel(
        static_cast<INVEN_TYPE>(1), item, item_count, previous_count,
        static_cast<eItemDelReason>(22), seller->getCurCharacName(),
        buyer->getCurCharacName());
    HistoryLog::WriteSellItem(seller->history_stream(),
                              item.getKey(), item.get_add_info());
    return 1;
}

}  // namespace private_store
