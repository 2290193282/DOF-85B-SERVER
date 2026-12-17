#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/trade/private_store_notifications.h"
#include "old_game/economy/trade/private_store_persistence_submission.h"
#include "common/config.h"

#include <cstring>
#include <vector>

#include "old_game/economy/mall/auction_server_proxy_abi.h"
#include "common/manager/global_data.h"
#include "common/manager/rdar_string_manager_abi.h"
#include "infra/log/format/trace.h"
#include "old_game/economy/mail/mail_trade_packets.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"

namespace private_store {

namespace {

class PrivateStoreRecallTransaction {
public:
    explicit PrivateStoreRecallTransaction(CPrivateStore* store)
        : store_(store),
          seller_(0),
          expected_inventory_(),
          desired_inventory_(),
          expected_memory_(),
          desired_memory_(),
          logs_(),
          persistence_(),
          prepared_(false),
          live_mutated_(false),
          submitted_(false),
          published_(false) {
        expected_inventory_.SetInventoryMemory(&expected_memory_);
        desired_inventory_.SetInventoryMemory(&desired_memory_);
        std::memset(desired_store_items_, 0, sizeof(desired_store_items_));
    }

    ~PrivateStoreRecallTransaction() {
        if (live_mutated_ && !submitted_) {
            Rollback();
        }
    }

    bool Prepare() {
        if (prepared_ || !store_ || store_->state != 2 ||
            store_->isDollCreated() || store_->items.size() < 14u ||
            !store_->seller || !store_->seller->getCurCharacInvenR() ||
            !store_->seller->getCurCharacInvenW()) {
            return false;
        }
        seller_ = store_->seller;
        if (!expected_inventory_.copy_transaction_state(
                *seller_->getCurCharacInvenR()) ||
            !desired_inventory_.copy_transaction_state(expected_inventory_)) {
            return false;
        }
        desired_inventory_.set_parent(0);
        std::memcpy(expected_store_items_,
                    &store_->items[0],
                    sizeof(expected_store_items_));

        for (int slot = 0; slot < 14; ++slot) {
            PrivateStoreItem& source = expected_store_items_[slot];
            const int state = source.GetState();
            if (state == 0) {
                continue;
            }
            if (state != 3 || !source.item.getKey() ||
                source.item.isAvatarItemType() ||
                source.item.IsCreatureItemType()) {
                return false;
            }
            const int inserted = desired_inventory_.insertItemIntoInventory(
                source.item, static_cast<eItemAddReason>(18), false, true);
            if (inserted < 0 ||
                desired_inventory_.CheckValidSlot(
                    static_cast<INVEN_TYPE>(1), inserted) != 1) {
                return false;
            }
            const Inven_Item resulting = desired_inventory_.GetInvenSlot(
                static_cast<INVEN_TYPE>(1), inserted);
            if (resulting.getKey() != source.item.getKey()) {
                return false;
            }
            RecallLog log;
            std::memcpy(&log.item, &source.item, sizeof(log.item));
            log.resulting_count = resulting.isEquipableItemType()
                ? 1
                : resulting.get_add_info();
            log.restored_count = source.item.isEquipableItemType()
                ? 1
                : source.item.get_add_info();
            logs_.push_back(log);
        }

        if (!persistence_.PrepareStoreSave(
                seller_, desired_store_items_, 14u, false)) {
            return false;
        }
        prepared_ = true;
        return true;
    }

    bool Commit() {
        if (!prepared_ || live_mutated_ || !store_ || !seller_ ||
            store_->seller != seller_ || store_->state != 2 ||
            store_->items.size() < 14u ||
            std::memcmp(&store_->items[0],
                        expected_store_items_,
                        sizeof(expected_store_items_)) != 0) {
            return false;
        }
        CInventory* const inventory = seller_->getCurCharacInvenW();
        if (!inventory ||
            !inventory->commit_transaction_state(expected_inventory_,
                                                  desired_inventory_)) {
            return false;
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
        if (!submitted_ || published_ || !seller_) {
            return;
        }
        for (std::vector<RecallLog>::const_iterator log = logs_.begin();
             log != logs_.end();
             ++log) {
            seller_->history_log().PrivateStoreItemAdd(
                static_cast<INVEN_TYPE>(1), log->item,
                log->resulting_count, log->restored_count,
                static_cast<eItemAddReason>(18),
                seller_->getCurCharacName(), seller_->getCurCharacName());
        }
        published_ = true;
    }

private:
    struct RecallLog {
        RecallLog() : item(), resulting_count(0), restored_count(0) {}
        Inven_Item item;
        int resulting_count;
        int restored_count;
    };

    void Rollback() {
        if (!live_mutated_ || !store_ || !seller_) {
            return;
        }
        std::memcpy(&store_->items[0],
                    expected_store_items_,
                    sizeof(expected_store_items_));
        (void)seller_->getCurCharacInvenW()->commit_transaction_state(
            desired_inventory_, expected_inventory_);
        live_mutated_ = false;
    }

    CPrivateStore* store_;
    CUser* seller_;
    CInventory expected_inventory_;
    CInventory desired_inventory_;
    InventoryMemory expected_memory_;
    InventoryMemory desired_memory_;
    PrivateStoreItem expected_store_items_[14];
    PrivateStoreItem desired_store_items_[14];
    std::vector<RecallLog> logs_;
    PrivateStorePersistenceBatch persistence_;
    bool prepared_;
    bool live_mutated_;
    bool submitted_;
    bool published_;
};

}  // namespace

// IDA_EA: 0x85C5CEC
// IDA_NAME: _ZN13private_store13CPrivateStore28RecallPrivateStoreItemToMailEv
// DEMANGLED: private_store::CPrivateStore::RecallPrivateStoreItemToMail(void)
int CPrivateStore::RecallPrivateStoreItemToMail() {
    if (!seller) {
        return 0;
    }
    Inven_Item mail_items[14];
    int item_count = 0;
    for (int slot = 0; slot <= 13; ++slot) {
        PrivateStoreItem& store_item = items[slot];
        if (store_item.GetState() == 3 && store_item.item.getKey()) {
            std::memcpy(&mail_items[item_count],
                        &store_item.item,
                        sizeof(mail_items[item_count]));
            ++item_count;
        }
    }
    char title[21] = {};
    char text[256] = {};
    const char* const title_text =
        g_scriptStringManager_.findString(4, "game_server_msg_183", 0);
    const char* const letter_text =
        g_scriptStringManager_.findString(4, "game_server_msg_186", 0);
    if (!title_text || !letter_text) {
        return 0;
    }
    std::strncpy(title, title_text, sizeof(title) - 1u);
    std::strncpy(text, letter_text, sizeof(text) - 1u);
    PrivateStoreItem empty_items[14];
    std::memset(empty_items, 0, sizeof(empty_items));
    PrivateStorePersistenceBatch submission;
    const bool mail_prepared =
        item_count <= 0 ||
        submission.PrepareItemMail(
            title, mail_items, static_cast<unsigned int>(item_count), 0u,
            static_cast<unsigned int>(seller->getCurCharacNo()), text,
            static_cast<int>(std::strlen(text)), 0u,
            static_cast<ENUM_SERVER_GROUP>(seller->GetServerGroup()), false);
    if (!mail_prepared ||
        !submission.PrepareStoreSave(seller, empty_items, 14u, true) ||
        !submission.Submit()) {
        cMyTrace trace(
            "bool private_store::CPrivateStore::RecallPrivateStoreItemToMail()",
            961, 5);
        trace("CPrivateStore::RecallPrivateStoreItemToMail Error - Mail Send Fail User(%d), Charac_no(%d), item_count(%d)",
              seller->get_acc_id(), seller->getCurCharacNo(), item_count);
        // Keep the staged store items intact.  The caller must not persist an
        // empty store unless the DB mail request was accepted.
        return 0;
    }

    ResetItems();
    return 1;
}

// IDA_EA: 0x85C63CA
// IDA_NAME: _ZN13private_store13CPrivateStore22RecallPrivateStoreItemEv
// DEMANGLED: private_store::CPrivateStore::RecallPrivateStoreItem(void)
int CPrivateStore::RecallPrivateStoreItem() {
    PrivateStoreRecallTransaction transaction(this);
    if (!transaction.Prepare() || !transaction.Commit()) {
        return 0;
    }
    transaction.Publish();
    return 1;
}

// IDA_EA: 0x85C5FD0
// IDA_NAME: _ZN13private_store13CPrivateStore18RemovePrivateStoreEb
// DEMANGLED: private_store::CPrivateStore::RemovePrivateStore(bool)
int CPrivateStore::RemovePrivateStore(bool force) {
    error_handler.Set(seller, 1, ENUM_CMDPACKET_REMOVE_PRIVATE_STORE);
    if (!seller) return 0;
    if (!manager) {
        error_handler.Do(58);
        return 0;
    }
    if (!state) {
        error_handler.Do(59);
        return 0;
    }

    CPacketBufPrivate packet;
    if (state == 2) {
        if (isDollCreated()) {
            if (!RecallPrivateStoreItemToMail()) {
                error_handler.Do(22);
                if (!force) return 0;
                // Forced teardown (for example disconnect) clears only the
                // live object.  Do not overwrite the previously saved store
                // row: it remains the durable recovery source on next login.
            }
        } else if (RecallPrivateStoreItem()) {
            seller->UpdateData();
            seller->send_itemspace(0);
            seller->send_itemspace(1);
            seller->getCurCharacInvenR()->SendItemLockListInven();
            seller->getCurCharacInvenR()->SendItemLockListAvatar();
        } else {
            error_handler.Do(22);
            if (!force) return 0;
        }
        if (!buyers.empty()) {
            if (packet.MakeNotipacketForceRemovePrivateStore() == 1) {
                SendUsers(&packet, 0, 0);
            }
        }
    }

    seller->history_log().RemovePrivateStore(position.zone.village,
                                              position.zone.area,
                                              seller->getCurCharacName());
    if (GlobalData::s_auction_proxy->IsRunning()) {
        PCK_AUCTION_CLOSE_PRIVATE_STORE_GA auction_packet;
        auction_packet.account_id = seller->get_acc_id();
        GlobalData::s_auction_proxy->SendPacket(
            reinterpret_cast<nsl::PACKET_HEADER*>(&auction_packet));
    }

    packet.MakeCmdpacketRemovePrivateStore();
    seller->Send(packet);
    if (packet.MakeNotipacketRemovePrivateStore(GetSellerIndex()) == 1) {
        CBroadcastPrivate::Send(position.zone.village, position.zone.area,
                                packet);
    }

    village_object::Zone zone(position.zone.village, position.zone.area);
    if (GlobalData::s_villageObjectMgr->unregister_object(zone,
                                                           &world_position) != 1) {
        LogManager::logFormat(
            1, "PrivateStore.cpp",
            "virtual bool private_store::CPrivateStore::RemovePrivateStore(bool)",
            0x473, "unregister_object error");
    }
    CUser* const owner = seller;
    const int user_uid = owner->get_unique_id();
    cMyTrace trace("virtual bool private_store::CPrivateStore::RemovePrivateStore(bool)",
                   1144, 0);
    trace("RemovePrivateStore() uid:%d\n", user_uid);
    // Clear the pooled object before releasing it.  FreeStoreSeller also
    // removes every buyer->store mapping that still targets this object, so a
    // later pool reuse cannot redirect a stale buyer into an unrelated shop.
    Clear();
    manager->FreeStoreSeller(owner);
    return 1;
}

}  // namespace private_store
