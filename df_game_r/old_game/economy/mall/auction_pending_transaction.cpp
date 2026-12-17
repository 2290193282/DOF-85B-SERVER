#include "old_game/economy/mall/auction_pending_transaction.h"
#include "old_game/economy/mall/auction_transaction_state_policy.h"

#include <cstring>
#include <map>
#include <new>

#include "common/config.h"
#include "common/manager/global_tools.h"
#include "common/manager/global_data.h"
#include "common/manager/ipg_runtime.h"
#include "common/manager/prepay_info_abi.h"
#include "common/manager/user_history_log_abi.h"
#include "infra/log/format/trace.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/mall/auction_client_protocol.h"
#include "old_game/economy/mall/auction_regist_item_return_abi.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"

namespace {

enum PendingStage {
    kRegistrationQuery = 1,
    kRegistrationQueryResolved = 2,
    kRegistrationCommit = 3,
    kNormalBiddingCommit = 4,
    kPointBiddingOwnerQuery = 5,
    kPointBiddingCommit = 6,
    kRegistrationTerminalPending = 7,
    kBiddingTerminalPending = 8,
    kPointBiddingBillingTerminal = 9,
    kRegistrationLocalCommit = 10,
    kPointBiddingBillingPrepare = 11,
};

uint32_t ReadKeyPart(const uint8_t* key) {
    uint32_t value = 0u;
    std::memcpy(&value, key, sizeof(value));
    return value;
}

bool RegistrationIdentityEquals(
    const oldsrv::auction_transaction::RegistrationIdentity& left,
    const oldsrv::auction_transaction::RegistrationIdentity& right) {
    return left.payment_type == right.payment_type &&
           left.item_space == right.item_space &&
           left.item_slot == right.item_slot &&
           left.item_index == right.item_index &&
           left.item_count == right.item_count &&
           left.starting_bid_total == right.starting_bid_total &&
           left.buyout_total == right.buyout_total &&
           left.unit_buyout_value == right.unit_buyout_value &&
           left.registration_duration_hours ==
               right.registration_duration_hours &&
           left.category_present == right.category_present &&
           (!left.category_present ||
            std::memcmp(&left.category,
                        &right.category,
                        sizeof(left.category)) == 0);
}

bool BiddingIdentityEquals(
    const oldsrv::auction_transaction::BiddingIdentity& left,
    const oldsrv::auction_transaction::BiddingIdentity& right) {
    return left.payment_type == right.payment_type &&
           left.bid_value == right.bid_value &&
           left.item_index_present == right.item_index_present &&
           (!left.item_index_present || left.item_index == right.item_index) &&
           std::memcmp(left.registration_key,
                       right.registration_key,
                       sizeof(left.registration_key)) == 0 &&
           std::memcmp(left.source_character_name,
                       right.source_character_name,
                       sizeof(left.source_character_name)) == 0;
}

bool RegistrationResponseMatches(
    const oldsrv::auction_transaction::RegistrationIdentity& expected,
    const AuctionResultAskRegistedItemNumPayload& response) {
    const bool sentinel = response.registed_item_count == -1 ||
                          response.registed_item_count == -2;
    const bool fields_match =
        response.item_space == expected.item_space &&
        response.item_slot == expected.item_slot &&
        response.item_index == expected.item_index &&
        response.item_count == static_cast<int32_t>(expected.item_count) &&
        response.field_15 == expected.starting_bid_total &&
        response.field_19 == expected.buyout_total;
    const bool category_match =
        !expected.category_present ||
        (response.field_1d ==
             static_cast<int32_t>(expected.registration_duration_hours) &&
         std::memcmp(&response.category,
                     &expected.category,
                     sizeof(expected.category)) == 0);
    return response.payment_type == expected.payment_type &&
           (sentinel || (fields_match && category_match));
}

class AuctionInventoryReservation {
public:
    AuctionInventoryReservation()
        : user_(0), live_(0), expected_memory_(0), desired_memory_(0),
          expected_(0), desired_(0), committed_(false), published_(false),
          registration_(false), avatar_(false), creature_(false),
          bound_login_time_(0), bound_login_tick_(0),
          item_slot_(0), item_count_(0),
          avatar_key_(0), creature_manager_(0), detached_creature_item_(0),
          creature_item_restored_to_manager_(false), creature_sender_(0) {
        item_snapshot_.reset();
        std::memset(avatar_ipg_no_, 0, sizeof(avatar_ipg_no_));
    }

    ~AuctionInventoryReservation() {
        if (committed_ && !published_) {
            static_cast<void>(Rollback());
        }
        if (detached_creature_item_ && creature_manager_) {
            static_cast<void>(
                creature_manager_->RestoreDetachedCreatureItemForAuction(
                    detached_creature_item_, item_snapshot_.get_add_info()));
            detached_creature_item_ = 0;
        }
        delete creature_sender_;
        delete desired_;
        delete expected_;
        delete desired_memory_;
        delete expected_memory_;
    }

    bool PrepareMoney(CUser* user, unsigned int amount, int reason) {
        if (!Begin(user) || amount == 0u ||
            static_cast<unsigned int>(expected_->get_money()) < amount) {
            return false;
        }
        const unsigned int final_money =
            static_cast<unsigned int>(expected_->get_money()) - amount;
        desired_->set_money(final_money);
        effects_.RecordMoneySubtract(final_money, amount, amount, reason);
        return effects_.Prepare(*user_);
    }

    bool PrepareRegistration(
        CUser* user,
        const oldsrv::auction_transaction::RegistrationReservationPlan& plan) {
        if (!Begin(user) || plan.registration_fee >
                                static_cast<unsigned int>(expected_->get_money()) ||
            (!plan.virtual_item &&
             (plan.inventory_type < 1 || plan.inventory_type > 3 ||
              plan.item_slot < 0 || plan.item_count <= 0 ||
              (plan.avatar_item && plan.inventory_type != 2) ||
              (plan.creature_item && plan.inventory_type != 3) ||
              ((plan.avatar_item || plan.creature_item ||
                plan.item.isEquipableItemType()) &&
               plan.item_count != 1)))) {
            return false;
        }
        registration_ = true;
        avatar_ = plan.avatar_item;
        creature_ = plan.creature_item;
        item_slot_ = plan.item_slot;
        item_count_ = plan.item_count;
        item_snapshot_ = plan.item;

        const unsigned int final_money =
            static_cast<unsigned int>(expected_->get_money()) -
            plan.registration_fee;
        desired_->set_money(final_money);
        if (plan.registration_fee != 0u) {
            effects_.RecordMoneySubtract(final_money,
                                         plan.registration_fee,
                                         plan.registration_fee,
                                         plan.money_reason);
        }

        if (!plan.virtual_item) {
            const Inven_Item before = expected_->GetInvenSlot(
                static_cast<INVEN_TYPE>(plan.inventory_type), plan.item_slot);
            if (std::memcmp(&before, &plan.item, sizeof(before)) != 0) {
                return false;
            }
            if (avatar_) {
                const char* const ipg_no =
                    expected_->GetAvatarItemMgrR()->GetIPGAgencyNo(
                        plan.item.add_info_);
                if (ipg_no) {
                    std::strncpy(avatar_ipg_no_,
                                 ipg_no,
                                 sizeof(avatar_ipg_no_) - 1u);
                }
                if (desired_->delete_item(static_cast<INVEN_TYPE>(2),
                                          plan.item_slot,
                                          1,
                                          static_cast<eItemDelReason>(5),
                                          false) != 1 ||
                    desired_->GetAvatarItemMgrW()->UnRegistItem(
                        plan.item.add_info_) != 1) {
                    return false;
                }
                avatar_key_ = plan.item.add_info_;
            } else if (creature_) {
                creature_manager_ = live_->GetCreatureMgrW();
                if (!creature_manager_ ||
                    !creature_manager_->FindCreatureItem(
                        item_snapshot_.get_add_info()) ||
                    !PrepareCreatureSender()) {
                    return false;
                }
                if (desired_->delete_item(static_cast<INVEN_TYPE>(3),
                                          plan.item_slot,
                                          plan.item_count,
                                          static_cast<eItemDelReason>(25),
                                          false) != 1) {
                    return false;
                }
            } else if (!lottery_transaction::PreviewDeleteInventoryItem(
                           *desired_,
                           static_cast<INVEN_TYPE>(plan.inventory_type),
                           plan.item_slot,
                           plan.item_count,
                           static_cast<eItemDelReason>(25),
                           effects_)) {
                return false;
            }
        }
        return effects_.Prepare(*user_);
    }

    bool Commit() {
        if (!user_ || !live_) {
            return false;
        }
        if (published_ && live_->transaction_state_equals(*desired_)) {
            return true;
        }
        if (published_ &&
            !live_->transaction_state_equals(*expected_)) {
            return false;
        }
        if (committed_) {
            if (live_->transaction_state_equals(*desired_)) {
                if (!creature_ || detached_creature_item_) {
                    return true;
                }
                creature_manager_ = live_->GetCreatureMgrW();
                detached_creature_item_ = creature_manager_
                    ? creature_manager_->DetachCreatureItemForAuction(
                          item_snapshot_.get_add_info())
                    : 0;
                return detached_creature_item_ != 0;
            }
            // A reconnect can reload the pre-commit DB image even though the
            // old CUser instance had already applied the in-memory CAS.  The
            // old boolean is never authoritative across an inventory owner
            // change: only the complete expected/desired image is.
            if (!live_->transaction_state_equals(*expected_)) {
                return false;
            }
            committed_ = false;
        }
        if (
            !live_->commit_transaction_state_reversible(
                *expected_, *desired_, replaced_avatar_manager_)) {
            return false;
        }
        committed_ = true;
        if (creature_) {
            creature_manager_ = live_->GetCreatureMgrW();
            detached_creature_item_ = creature_manager_
                ? creature_manager_->DetachCreatureItemForAuction(
                      item_snapshot_.get_add_info())
                : 0;
            if (!detached_creature_item_) {
                if (published_ && creature_manager_ &&
                    !creature_manager_->FindCreatureItem(
                        item_snapshot_.get_add_info())) {
                    // The terminal business effects were already published
                    // before a client-send failure.  A reloaded manager that
                    // already lacks the row needs only the local inventory
                    // image reconciliation; no second detached handle or DB
                    // publication is required.
                    return true;
                }
                // A failed compensating CAS deliberately leaves committed_
                // true.  The next same-result retry must reacquire the one
                // creature handle before Commit can report success.
                static_cast<void>(Rollback());
                return false;
            }
            if (published_) {
                // Reconcile a stale expected DB/session image after the
                // business terminal was already published.  Remove and free
                // the reloaded manager object exactly once without replaying
                // history, effects, or the auction DB sender.
                creature_manager_->ReleaseDetachedCreatureItemForAuction(
                    detached_creature_item_);
                detached_creature_item_ = 0;
            }
        }
        return true;
    }

    bool Rollback() {
        if (!live_) {
            return false;
        }
        if (live_->transaction_state_equals(*expected_)) {
            committed_ = false;
            creature_item_restored_to_manager_ = false;
            return true;
        }
        if (!live_->transaction_state_equals(*desired_)) {
            return false;
        }
        if (!committed_) {
            if (!PrepareRollbackAvatarManager()) {
                return false;
            }
            committed_ = true;
        }
        if (detached_creature_item_ && creature_manager_) {
            if (creature_manager_->RestoreDetachedCreatureItemForAuction(
                    detached_creature_item_,
                    item_snapshot_.get_add_info()) != 1) {
                return false;
            }
            detached_creature_item_ = 0;
            creature_item_restored_to_manager_ = true;
        }
        if (!live_->rollback_transaction_state(
                *desired_, *expected_, replaced_avatar_manager_)) {
            // Keep the creature invisible while the inventory image is still
            // the committed (slot-deleted) image.  If re-detach itself is
            // faulted, the manager remains the single explicit owner and the
            // flag makes the next retry finish the inventory half first.
            if (creature_item_restored_to_manager_ && creature_manager_) {
                user_creature::CCreatureItem* const redetached =
                    creature_manager_->DetachCreatureItemForAuction(
                        item_snapshot_.get_add_info());
                if (redetached) {
                    detached_creature_item_ = redetached;
                    creature_item_restored_to_manager_ = false;
                }
            }
            return false;
        }
        committed_ = false;
        creature_item_restored_to_manager_ = false;
        return true;
    }

    bool Publish() {
        if (!committed_ || !user_ || !live_) {
            return false;
        }
        if (published_) {
            return true;
        }
        if (creature_) {
            if (!detached_creature_item_ || !creature_sender_ ||
                creature_sender_->Send() != 1) {
                // The auction service already chose success.  A transient DB
                // queue failure must retain the committed inventory image and
                // the unique detached creature handle for a same-result retry;
                // rolling back here would duplicate a remotely listed item.
                static_cast<void>(PrepareCreatureSender());
                return false;
            }
            delete creature_sender_;
            creature_sender_ = 0;
            if (detached_creature_item_ && creature_manager_) {
                creature_manager_->ReleaseDetachedCreatureItemForAuction(
                    detached_creature_item_);
                detached_creature_item_ = 0;
            }
        }
        effects_.Publish(*user_);
        if (registration_ && item_snapshot_.item_id_ != 0) {
            if (avatar_) {
                user_->history_log().AvatarItemDel(
                    item_snapshot_.item_id_,
                    item_snapshot_.add_info_,
                    avatar_ipg_no_,
                    static_cast<eAvatarItemDelReason>(5));
                live_->SendAvatarEvent(
                    54,
                    avatar_key_,
                    4,
                    item_slot_ + oldsrv::config::kAvatarInventorySlotBase,
                    0);
            } else if (creature_) {
                user_->history_log().CreatureItemDel(
                    static_cast<INVEN_TYPE>(3),
                    item_snapshot_.item_id_,
                    0,
                    item_count_,
                    item_snapshot_.item_category_,
                    static_cast<eItemDelReason>(25));
            }
            user_->SaveInventory();
        } else if (registration_) {
            user_->SaveInventory();
        } else {
            user_->SaveMoneyCoin();
        }
        published_ = true;
        return true;
    }

    void SuspendOwner() {
        user_ = 0;
        live_ = 0;
        creature_manager_ = 0;
        delete creature_sender_;
        creature_sender_ = 0;
    }

    bool Rebind(CUser* user, bool service_success) {
        if (!user) {
            return false;
        }
        const int next_login_time = user->GetLoginTime();
        const int next_login_tick = user->getCurCharacR()
            ? user->GetLoginTick()
            : 0;
        const bool owner_generation_changed =
            bound_login_time_ != next_login_time ||
            bound_login_tick_ != next_login_tick;
        user_ = user;
        live_ = user->getCurCharacInvenW();
        if (!live_) {
            user_ = 0;
            return false;
        }
        const bool live_is_expected =
            live_->transaction_state_equals(*expected_);
        const bool live_is_desired =
            live_->transaction_state_equals(*desired_);
        if (!live_is_expected && !live_is_desired) {
            user_ = 0;
            live_ = 0;
            return false;
        }
        committed_ = live_is_desired;
        if (!service_success && committed_ &&
            !PrepareRollbackAvatarManager()) {
            user_ = 0;
            live_ = 0;
            return false;
        }
        if (creature_) {
            creature_manager_ = live_->GetCreatureMgrW();
            if (!creature_manager_) {
                user_ = 0;
                live_ = 0;
                creature_manager_ = 0;
                return false;
            }
            if (owner_generation_changed && detached_creature_item_) {
                // A detached creature object is independently owned after it
                // leaves the old manager map.  Release that old-generation
                // object exactly once before adopting/detaching the freshly
                // loaded manager row; never overwrite the raw handle.
                creature_manager_->ReleaseDetachedCreatureItemForAuction(
                    detached_creature_item_);
                detached_creature_item_ = 0;
                creature_item_restored_to_manager_ = false;
            }
            if (service_success && committed_ && !published_ &&
                !detached_creature_item_) {
                detached_creature_item_ =
                    creature_manager_->DetachCreatureItemForAuction(
                        item_snapshot_.get_add_info());
                if (!detached_creature_item_) {
                    user_ = 0;
                    live_ = 0;
                    creature_manager_ = 0;
                    return false;
                }
            }
            if (service_success && !published_ &&
                !PrepareCreatureSender()) {
                user_ = 0;
                live_ = 0;
                creature_manager_ = 0;
                return false;
            }
        }
        bound_login_time_ = next_login_time;
        bound_login_tick_ = next_login_tick;
        return true;
    }

    bool IsTerminalState(bool service_success) const {
        return live_ && (service_success
            ? live_->transaction_state_equals(*desired_)
            : live_->transaction_state_equals(*expected_));
    }

private:
    bool PrepareRollbackAvatarManager() {
        const WongWork::CAvatarItemMgr* const expected_avatar_manager =
            expected_ ? expected_->GetAvatarItemMgrR() : 0;
        if (!expected_avatar_manager) {
            return false;
        }
        WongWork::CAvatarItemMgr prepared;
        if (!prepared.copy_transaction_state_from(
                *expected_avatar_manager)) {
            return false;
        }
        replaced_avatar_manager_.swap_transaction_state(prepared);
        return true;
    }

    bool PrepareCreatureSender() {
        delete creature_sender_;
        creature_sender_ = 0;
        if (!user_ || !creature_manager_) {
            return false;
        }
        creature_sender_ =
            new (std::nothrow) user_creature::CDBMsgSender(
                static_cast<ENUM_INTERNALPACKET>(138), user_);
        return creature_sender_ &&
               creature_sender_->AuctionRegist(
                   &item_snapshot_,
                   user_->getCurCharacNo(),
                   item_slot_,
                   25,
                   creature_manager_->GetCreatureItemSize()) == 1;
    }

    bool Begin(CUser* user) {
        if (user_ || !user) {
            return false;
        }
        expected_memory_ = new (std::nothrow) InventoryMemory;
        desired_memory_ = new (std::nothrow) InventoryMemory;
        expected_ = new (std::nothrow) CInventory;
        desired_ = new (std::nothrow) CInventory;
        if (!expected_memory_ || !desired_memory_ || !expected_ || !desired_ ||
            !expected_->SetInventoryMemory(expected_memory_) ||
            !desired_->SetInventoryMemory(desired_memory_)) {
            return false;
        }
        user_ = user;
        live_ = user->getCurCharacInvenW();
        if (!live_ || !expected_->copy_transaction_state(*live_) ||
            !desired_->copy_transaction_state(*expected_)) {
            user_ = 0;
            live_ = 0;
            return false;
        }
        bound_login_time_ = user->GetLoginTime();
        bound_login_tick_ = user->getCurCharacR()
            ? user->GetLoginTick()
            : 0;
        // All preview deletes must stay isolated from CUser callbacks.
        desired_->set_parent(0);
        effects_.Clear();
        return true;
    }

    AuctionInventoryReservation(const AuctionInventoryReservation&);
    AuctionInventoryReservation& operator=(
        const AuctionInventoryReservation&);

    CUser* user_;
    CInventory* live_;
    InventoryMemory* expected_memory_;
    InventoryMemory* desired_memory_;
    CInventory* expected_;
    CInventory* desired_;
    lottery_transaction::InventoryEffectJournal effects_;
    bool committed_;
    bool published_;
    bool registration_;
    bool avatar_;
    bool creature_;
    int bound_login_time_;
    int bound_login_tick_;
    int item_slot_;
    int item_count_;
    Inven_Item item_snapshot_;
    int avatar_key_;
    char avatar_ipg_no_[24];
    WongWork::CAvatarItemMgr replaced_avatar_manager_;
    user_creature::CCreatureMgr* creature_manager_;
    user_creature::CCreatureItem* detached_creature_item_;
    bool creature_item_restored_to_manager_;
    user_creature::CDBMsgSender* creature_sender_;
};

struct PendingAuctionOperation {
    PendingAuctionOperation()
        : route_uid(-1), account_id(0u), character_no(0u), login_time(0),
          character_login_tick(0), stage(kRegistrationQuery),
          terminal_success(false), terminal_decision_set(false),
          terminal_error_code(0u), terminal_business_finalized(false),
          finalizing(false), point_purchases_attached(false),
          point_purchases_finished(false), point_cleanup_only(false),
          reservation(0) {
        std::memset(&point_purchases, 0, sizeof(point_purchases));
        point_purchases.primary_transaction.init();
        point_purchases.secondary_transaction.init();
    }

    ~PendingAuctionOperation() { delete reservation; }

    int route_uid;
    uint32_t account_id;
    uint32_t character_no;
    int login_time;
    int character_login_tick;
    PendingStage stage;
    bool terminal_success;
    bool terminal_decision_set;
    uint8_t terminal_error_code;
    bool terminal_business_finalized;
    bool finalizing;
    bool point_purchases_attached;
    bool point_purchases_finished;
    bool point_cleanup_only;
    oldsrv::auction_transaction::RegistrationIdentity registration;
    oldsrv::auction_transaction::BiddingIdentity bidding;
    ItemVendingMachine::AuctionNeedInfo point_purchases;
    AuctionInventoryReservation* reservation;
};

Mutex& AuctionTransactionMutex() {
    static Mutex mutex;
    return mutex;
}

std::map<int, PendingAuctionOperation*>& PendingAuctionOperations() {
    static std::map<int, PendingAuctionOperation*> pending;
    return pending;
}

typedef std::pair<uint32_t, uint32_t> AuctionOwnerKey;

std::map<AuctionOwnerKey, PendingAuctionOperation*>&
DeferredAuctionOperations() {
    static std::map<AuctionOwnerKey, PendingAuctionOperation*> deferred;
    return deferred;
}

std::map<int, PendingAuctionOperation*>& BlockedAuctionRouteOperations() {
    static std::map<int, PendingAuctionOperation*> blocked;
    return blocked;
}

// A billing prepare can return a live transaction handle even when its
// normal pending lane cannot be attached (for example, an injected stage or
// allocation failure).  These owner-keyed cleanup sagas are independent of
// the recyclable route UID and remain the unique owner of every such handle
// until cancellation and the exact client failure response both complete.
typedef std::multimap<AuctionOwnerKey, PendingAuctionOperation*>
    AuctionBillingCleanupMap;

AuctionBillingCleanupMap& OrphanedPointBillingCleanups() {
    static AuctionBillingCleanupMap cleanups;
    return cleanups;
}

AuctionOwnerKey OwnerKey(const PendingAuctionOperation& operation) {
    return AuctionOwnerKey(operation.account_id, operation.character_no);
}

AuctionOwnerKey OwnerKey(CUser* user) {
    return AuctionOwnerKey(static_cast<uint32_t>(user->get_acc_id()),
                           static_cast<uint32_t>(user->getCurCharacNo()));
}

bool IsOwner(const PendingAuctionOperation& pending, CUser* user) {
    return user &&
           pending.account_id == static_cast<uint32_t>(user->get_acc_id()) &&
           pending.character_no ==
               static_cast<uint32_t>(user->getCurCharacNo()) &&
           pending.login_time == user->GetLoginTime() &&
           user->getCurCharacR() &&
           pending.character_login_tick == user->GetLoginTick();
}

void BindOwnerSession(PendingAuctionOperation& operation, CUser* user) {
    operation.login_time = user->GetLoginTime();
    operation.character_login_tick = user->getCurCharacR()
                                         ? user->GetLoginTick()
                                         : 0;
}

Taiwan::TaiwanCash* GetAuctionBillingCash() {
    if (!GlobalData::s_pIPGHelper) {
        return 0;
    }
    WongWork::IPG::CIPGMgr* const manager =
        GlobalData::s_pIPGHelper->GetIPGMgr();
    return manager ? manager->getBillingCash() : 0;
}

bool BillingTransactionEquals(const Taiwan::BillTransaction& left,
                              const Taiwan::BillTransaction& right) {
    return left.status == right.status &&
           left.transaction_id == right.transaction_id;
}

bool ValidatePointBiddingPrePay(const PendingAuctionOperation& operation) {
    CPrePayInfoMgr* const manager = G_CPrePayInfoMgr();
    if (!manager) {
        return false;
    }
    PrePayInfo* info = manager->FindPrePayInfo(
        static_cast<int>(operation.character_no));
    if (!info) {
        PrePayInfo prepared = {};
        prepared.auction_transaction_low =
            ReadKeyPart(operation.bidding.registration_key);
        prepared.auction_transaction_high =
            ReadKeyPart(operation.bidding.registration_key + 4u);
        prepared.billing_item_id =
            static_cast<int>(operation.bidding.bid_value);
        prepared.secondary_billing_item_id =
            operation.point_purchases.auction_tax;
        prepared.primary_transaction =
            operation.point_purchases.primary_transaction;
        prepared.secondary_transaction =
            operation.point_purchases.secondary_transaction;
        manager->InsertPrePayInfo(
            static_cast<int>(operation.character_no), prepared);
        info = manager->FindPrePayInfo(
            static_cast<int>(operation.character_no));
    }
    return info &&
           info->auction_transaction_low ==
               ReadKeyPart(operation.bidding.registration_key) &&
           info->auction_transaction_high ==
               ReadKeyPart(operation.bidding.registration_key + 4u) &&
           info->billing_item_id ==
               static_cast<int>(operation.bidding.bid_value) &&
           info->secondary_billing_item_id ==
               operation.point_purchases.auction_tax &&
           BillingTransactionEquals(
               info->primary_transaction,
               operation.point_purchases.primary_transaction) &&
           BillingTransactionEquals(
               info->secondary_transaction,
               operation.point_purchases.secondary_transaction);
}

bool FinishPointBillingLeg(CUser* user,
                           Taiwan::TaiwanCash* billing_cash,
                           Taiwan::BillTransaction& transaction,
                           int item_id,
                           bool confirm) {
    if (transaction.transaction_id == 0u) {
        return true;
    }
    if (!user || !billing_cash) {
        return false;
    }
    const int result = confirm
        ? billing_cash->confirm(transaction)
        : billing_cash->cancel(transaction);
    if (!CheckBillingErrorCode(result)) {
        char confirm_action[] = "confirm";
        char rollback_action[] = "rollback";
        user->history_log().BillingFail(
            static_cast<ENUM_BILLING_TYPE>(2),
            transaction.transaction_id,
            item_id,
            result,
            confirm ? confirm_action : rollback_action);
        return false;
    }
    user->history_log().BillingSuccess(
        static_cast<ENUM_BILLING_TYPE>(2),
        transaction.transaction_id,
        item_id);
    transaction.init();
    return true;
}

bool FinishPointBiddingPurchases(PendingAuctionOperation& operation,
                                 CUser* user,
                                 bool service_success) {
    if (operation.point_purchases_finished) {
        if (user) {
            user->SetBuyingGold(false);
        }
        return true;
    }
    if (!operation.point_purchases_attached) {
        return false;
    }
    if (!auction_billing::HasPreparedAuctionPurchases(
            operation.point_purchases)) {
        operation.point_purchases_attached = false;
        operation.point_purchases_finished = true;
        if (user) {
            user->SetBuyingGold(false);
        }
        return true;
    }
    CPrePayInfoMgr* const prepay_manager = G_CPrePayInfoMgr();
    const bool exact_prepay = prepay_manager &&
        ValidatePointBiddingPrePay(operation);
    // A service success confirms charge, so all three owners (pending,
    // relay, and PrePay mirror) must agree before either billing leg moves.
    // A failure/cleanup is allowed to cancel from the authoritative pending
    // handles even when the compatibility PrePay mirror is unavailable.
    if (service_success && !exact_prepay) {
        return false;
    }
    Taiwan::TaiwanCash* const billing_cash = GetAuctionBillingCash();
    if (!billing_cash) {
        return false;
    }

    // Confirmation follows the original primary->tax order.  Cancellation
    // unwinds tax->primary.  A completed leg is cleared immediately, so a
    // retry can never submit that external transaction twice.
    bool primary_finished = true;
    bool secondary_finished = true;
    if (service_success) {
        primary_finished = FinishPointBillingLeg(
            user,
            billing_cash,
            operation.point_purchases.primary_transaction,
            static_cast<int>(operation.bidding.bid_value),
            true);
        secondary_finished = FinishPointBillingLeg(
            user,
            billing_cash,
            operation.point_purchases.secondary_transaction,
            operation.point_purchases.auction_tax,
            true);
    } else {
        secondary_finished = FinishPointBillingLeg(
            user,
            billing_cash,
            operation.point_purchases.secondary_transaction,
            operation.point_purchases.auction_tax,
            false);
        primary_finished = FinishPointBillingLeg(
            user,
            billing_cash,
            operation.point_purchases.primary_transaction,
            static_cast<int>(operation.bidding.bid_value),
            false);
    }

    PrePayInfo* const info = exact_prepay
        ? prepay_manager->FindPrePayInfo(
              static_cast<int>(operation.character_no))
        : 0;
    if (info) {
        info->primary_transaction =
            operation.point_purchases.primary_transaction;
        info->secondary_transaction =
            operation.point_purchases.secondary_transaction;
    }
    if (!primary_finished || !secondary_finished) {
        return false;
    }
    if (exact_prepay) {
        prepay_manager->DeletePrePayInfo(
            static_cast<int>(operation.character_no));
    }
    operation.point_purchases_attached = false;
    operation.point_purchases_finished = true;
    if (user) {
        user->SetBuyingGold(false);
    }
    return true;
}

PendingAuctionOperation* NewOperation(CUser* user, PendingStage stage) {
    PendingAuctionOperation* const operation =
        new (std::nothrow) PendingAuctionOperation;
    if (!operation) {
        return 0;
    }
    operation->account_id = static_cast<uint32_t>(user->get_acc_id());
    operation->character_no =
        static_cast<uint32_t>(user->getCurCharacNo());
    BindOwnerSession(*operation, user);
    operation->route_uid = user->GetUID();
    operation->stage = stage;
    return operation;
}

bool InsertOperation(CUser* user, PendingAuctionOperation* operation) {
    if (!user || !operation) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    if (OrphanedPointBillingCleanups().find(OwnerKey(user)) !=
        OrphanedPointBillingCleanups().end()) {
        return false;
    }
    if (BlockedAuctionRouteOperations().find(user->GetUID()) !=
        BlockedAuctionRouteOperations().end()) {
        return false;
    }
    std::map<int, PendingAuctionOperation*>::iterator occupied =
        pending.find(user->GetUID());
    if (occupied != pending.end()) {
        // Never guess failure merely because the route UID was recycled.
        // The outstanding service response is the only authority for the
        // terminal decision; the bridge moves it to the stable owner-keyed
        // deferred map once that exact response arrives.
        return false;
    }
    pending[user->GetUID()] = operation;
    return true;
}

bool IsTerminalStage(PendingStage stage) {
    return stage == kRegistrationTerminalPending ||
           stage == kBiddingTerminalPending ||
           stage == kPointBiddingBillingTerminal;
}

int TerminalCommand(const PendingAuctionOperation& operation) {
    return operation.stage == kRegistrationTerminalPending
        ? ENUM_CMDPACKET_AUCTION_REGIST_ITEM
        : ENUM_CMDPACKET_AUCTION_BIDDING;
}

uint8_t TerminalPaymentType(const PendingAuctionOperation& operation) {
    return operation.stage == kRegistrationTerminalPending
        ? operation.registration.payment_type
        : operation.bidding.payment_type;
}

bool MoveOperationToDeferredLocked(
    std::map<int, PendingAuctionOperation*>& pending,
    std::map<int, PendingAuctionOperation*>::iterator found) {
    if (found == pending.end() || !found->second ||
        !IsTerminalStage(found->second->stage) ||
        !found->second->terminal_decision_set ||
        found->second->finalizing) {
        return false;
    }
    PendingAuctionOperation* const operation = found->second;
    std::map<AuctionOwnerKey, PendingAuctionOperation*>& deferred =
        DeferredAuctionOperations();
    const AuctionOwnerKey owner_key = OwnerKey(*operation);
    std::map<AuctionOwnerKey, PendingAuctionOperation*>::iterator occupied =
        deferred.find(owner_key);
    if (occupied != deferred.end() && occupied->second != operation) {
        return false;
    }
    std::map<int, PendingAuctionOperation*>& blocked =
        BlockedAuctionRouteOperations();
    std::map<int, PendingAuctionOperation*>::iterator blocked_route =
        blocked.find(operation->route_uid);
    if (blocked_route != blocked.end() &&
        blocked_route->second != operation) {
        return false;
    }
    if (operation->reservation) {
        operation->reservation->SuspendOwner();
    }
    deferred[owner_key] = operation;
    blocked[operation->route_uid] = operation;
    pending.erase(found);
    return true;
}

bool FinalizeTerminalBusiness(PendingAuctionOperation& operation,
                              CUser* user) {
    if (operation.terminal_business_finalized) {
        return true;
    }
    bool finalized = true;
    if (operation.stage == kRegistrationTerminalPending) {
        if (operation.reservation) {
            finalized = operation.terminal_success
                ? operation.reservation->Commit()
                : operation.reservation->Rollback();
            if (finalized && operation.terminal_success) {
                finalized = operation.reservation->Publish();
            }
        }
    } else {
        if (operation.bidding.payment_type == 1u) {
            finalized = FinishPointBiddingPurchases(
                operation, user, operation.terminal_success);
        }
        if (finalized && operation.reservation) {
            if (operation.terminal_success) {
                // A reconnect can reload the expected DB image after the old
                // session's in-memory money reservation.  Reconcile it to the
                // desired image before publishing; a stale committed_ flag is
                // never sufficient evidence for a free successful bid.
                finalized = operation.reservation->Commit() &&
                            operation.reservation->Publish();
            } else {
                finalized = operation.reservation->Rollback();
            }
        }
    }
    if (finalized) {
        operation.terminal_business_finalized = true;
    }
    return finalized;
}

bool ResumeDeferredOperationInternal(CUser* user) {
    if (!user || !user->getCurCharacR()) {
        return false;
    }

    PendingAuctionOperation* operation = 0;
    enum OperationOwner {
        kActiveRouteOwner,
        kDeferredStableOwner,
        kBillingCleanupOwner,
    } operation_owner = kActiveRouteOwner;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        AuctionBillingCleanupMap& billing_cleanups =
            OrphanedPointBillingCleanups();
        AuctionBillingCleanupMap::iterator cleanup =
            billing_cleanups.find(OwnerKey(user));
        if (cleanup != billing_cleanups.end()) {
            operation = cleanup->second;
            operation_owner = kBillingCleanupOwner;
        } else {
            std::map<AuctionOwnerKey, PendingAuctionOperation*>& deferred =
                DeferredAuctionOperations();
            std::map<AuctionOwnerKey, PendingAuctionOperation*>::iterator
                found = deferred.find(OwnerKey(user));
            if (found != deferred.end()) {
                operation = found->second;
                operation_owner = kDeferredStableOwner;
            } else {
                std::map<int, PendingAuctionOperation*>& pending =
                    PendingAuctionOperations();
                std::map<int, PendingAuctionOperation*>::iterator active =
                    pending.find(user->GetUID());
                if (active != pending.end() &&
                    IsTerminalStage(active->second->stage) &&
                    active->second->terminal_decision_set &&
                    IsOwner(*active->second, user)) {
                    operation = active->second;
                }
            }
        }
        if (!operation) {
            return true;
        }
        if (!IsTerminalStage(operation->stage) ||
            !operation->terminal_decision_set || operation->finalizing) {
            return false;
        }
        operation->finalizing = true;
        BindOwnerSession(*operation, user);
    }

    PacketGuard response;
    const bool packet_ready =
        auction_client_protocol::BuildSimpleAuctionResult(
            *response.get(),
            TerminalCommand(*operation),
            operation->terminal_success,
            operation->terminal_error_code,
            TerminalPaymentType(*operation));
    bool rebound = true;
    if (packet_ready && operation->reservation) {
        // Every terminal retry validates the complete live image, including
        // a same-session Send failure and an active terminal stage.  This is
        // intentionally not conditional on the deferred-map source.
        rebound = operation->reservation->Rebind(
            user, operation->terminal_success);
    }
    bool terminal_image_ready = true;
    if (packet_ready && rebound && operation->reservation &&
        operation->terminal_business_finalized &&
        !operation->reservation->IsTerminalState(
            operation->terminal_success)) {
        // Business side effects (history/events/DB sender) were already
        // published before a failed client Send.  A reconnect may reload the
        // opposite inventory image; replay only the reversible state CAS,
        // never the external effects.
        terminal_image_ready = operation->terminal_success
            ? operation->reservation->Commit()
            : operation->reservation->Rollback();
    }
    const bool business_finalized = packet_ready && rebound &&
        terminal_image_ready &&
        FinalizeTerminalBusiness(*operation, user);
    const bool response_sent = business_finalized &&
        user->Send(response) != 0;
    if (!response_sent) {
        MutexGuard lock(&AuctionTransactionMutex());
        operation->finalizing = false;
        return false;
    }

    bool removed = false;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        if (operation_owner == kBillingCleanupOwner) {
            AuctionBillingCleanupMap& cleanups =
                OrphanedPointBillingCleanups();
            std::pair<AuctionBillingCleanupMap::iterator,
                      AuctionBillingCleanupMap::iterator> range =
                cleanups.equal_range(OwnerKey(*operation));
            for (AuctionBillingCleanupMap::iterator found = range.first;
                 found != range.second;
                 ++found) {
                if (found->second == operation) {
                    cleanups.erase(found);
                    removed = true;
                    break;
                }
            }
        } else if (operation_owner == kDeferredStableOwner) {
            std::map<AuctionOwnerKey, PendingAuctionOperation*>& deferred =
                DeferredAuctionOperations();
            std::map<AuctionOwnerKey, PendingAuctionOperation*>::iterator found =
                deferred.find(OwnerKey(*operation));
            if (found != deferred.end() && found->second == operation) {
                deferred.erase(found);
                removed = true;
            }
        } else {
            std::map<int, PendingAuctionOperation*>& pending =
                PendingAuctionOperations();
            std::map<int, PendingAuctionOperation*>::iterator found =
                pending.find(operation->route_uid);
            if (found != pending.end() && found->second == operation) {
                pending.erase(found);
                removed = true;
            }
        }
        std::map<int, PendingAuctionOperation*>& blocked =
            BlockedAuctionRouteOperations();
        std::map<int, PendingAuctionOperation*>::iterator blocked_route =
            blocked.find(operation->route_uid);
        if (blocked_route != blocked.end() &&
            blocked_route->second == operation) {
            blocked.erase(blocked_route);
        }
        if (!removed) {
            operation->finalizing = false;
        }
    }
    if (!removed) {
        return false;
    }
    delete operation;
    // A rare attach-failure cleanup can coexist with the original stable
    // owner saga.  Drain every owner-keyed terminal record before allowing a
    // fresh auction command; one successful cleanup must not expose a window
    // in front of the next deferred mutation.
    return ResumeDeferredOperationInternal(user);
}

}  // namespace

namespace oldsrv {
namespace auction_transaction {

bool ResumeDeferredAuctionOperation(CUser* user) {
    return ResumeDeferredOperationInternal(user);
}

RegistrationIdentity::RegistrationIdentity()
    : payment_type(0u), item_space(0u), item_slot(0u), item_index(0u),
      item_count(0u), starting_bid_total(0), buyout_total(0),
      unit_buyout_value(0), registration_duration_hours(0u),
      category_present(false), category() {}

RegistrationReservationPlan::RegistrationReservationPlan()
    : inventory_type(0), item_slot(0), item_count(0), registration_fee(0u),
      money_reason(25), virtual_item(false), avatar_item(false),
      creature_item(false), item() {
    item.reset();
}

BiddingIdentity::BiddingIdentity()
    : payment_type(0u), bid_value(0u), item_index_present(false),
      item_index(0u) {
    std::memset(registration_key, 0, sizeof(registration_key));
    std::memset(source_character_name, 0, sizeof(source_character_name));
}

bool BeginRegistrationQuery(CUser* user,
                            const RegistrationIdentity& identity) {
    if (!user || identity.payment_type > 1u ||
        !ResumeDeferredOperationInternal(user)) {
        return false;
    }
    PendingAuctionOperation* const operation =
        NewOperation(user, kRegistrationQuery);
    if (!operation) {
        return false;
    }
    operation->registration = identity;
    if (!InsertOperation(user, operation)) {
        delete operation;
        return false;
    }
    return true;
}

void CancelRegistrationQuery(CUser* user,
                             const RegistrationIdentity& identity) {
    if (!user) {
        return;
    }
    PendingAuctionOperation* operation = 0;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found == pending.end() ||
            (found->second->stage != kRegistrationQuery &&
             found->second->stage != kRegistrationQueryResolved) ||
            !IsOwner(*found->second, user) ||
            !RegistrationIdentityEquals(found->second->registration,
                                        identity)) {
            return;
        }
        operation = found->second;
        pending.erase(found);
    }
    delete operation;
}

Resolution ResolveRegistrationQuery(
    CUser* user,
    const AuctionResultAskRegistedItemNumPayload& response,
    RegistrationIdentity* identity) {
    if (!user || !identity || response.payment_type > 1u) {
        return RESOLUTION_NO_MATCH;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(user->GetUID());
    if (found == pending.end() ||
        found->second->stage != kRegistrationQuery ||
        !IsOwner(*found->second, user)) {
        return RESOLUTION_NO_MATCH;
    }
    PendingAuctionOperation& operation = *found->second;
    const RegistrationIdentity& expected = operation.registration;
    // Point reply id3 ends before field_1d/category; the shared matcher only
    // authenticates those normal-only fields when category_present is true.
    if (!RegistrationResponseMatches(expected, response)) {
        return RESOLUTION_NO_MATCH;
    }
    *identity = expected;
    operation.stage = kRegistrationQueryResolved;
    return RESOLUTION_MATCHED_OWNER;
}

bool BeginRegistrationCommit(CUser* user,
                             const RegistrationIdentity& identity,
                             const RegistrationReservationPlan& plan) {
    if (!user || identity.payment_type > 1u) {
        return false;
    }
    AuctionInventoryReservation* const reservation =
        new (std::nothrow) AuctionInventoryReservation;
    if (!reservation ||
        !reservation->PrepareRegistration(user, plan)) {
        delete reservation;
        return false;
    }
    PendingAuctionOperation* operation = 0;
    {
        // Install the complete compensator before touching live inventory.
        // kRegistrationLocalCommit is not deliverable by the service bridge,
        // so a response can never race ahead of the local reversible CAS.
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found != pending.end() &&
            found->second->stage == kRegistrationQueryResolved &&
            IsOwner(*found->second, user) &&
            RegistrationIdentityEquals(found->second->registration,
                                       identity) &&
            !found->second->reservation) {
            found->second->reservation = reservation;
            found->second->stage = kRegistrationLocalCommit;
            operation = found->second;
        }
    }
    if (!operation) {
        delete reservation;
        return false;
    }

    // This is the only mutation allowed before REGISTER: a complete,
    // reversible expected->desired transition whose rollback token is
    // already owned by the pending lane.  Publish/DB/history remain terminal
    // success work.
    const bool committed = operation->reservation->Commit();
    bool ready = false;
    if (IsRegistrationReadyForService(true, committed, false)) {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found != pending.end() && found->second == operation &&
            found->second->stage == kRegistrationLocalCommit &&
            IsOwner(*found->second, user) &&
            RegistrationIdentityEquals(found->second->registration,
                                       identity) &&
            found->second->reservation == reservation &&
            !found->second->terminal_decision_set) {
            found->second->stage = kRegistrationCommit;
            ready = true;
        }
    }
    // On failure the reservation deliberately stays in
    // kRegistrationLocalCommit.  The caller records one local failure through
    // CancelRegistrationCommit; its terminal saga retries an exact Rollback
    // instead of destroying a possibly committed item/fee image.
    return ready;
}

bool CancelRegistrationCommit(CUser* user,
                              const RegistrationIdentity& identity,
                              uint8_t error_code) {
    if (!user) {
        return false;
    }
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found == pending.end() ||
            (found->second->stage != kRegistrationQueryResolved &&
             found->second->stage != kRegistrationLocalCommit &&
             found->second->stage != kRegistrationCommit) ||
            !IsOwner(*found->second, user) ||
            !RegistrationIdentityEquals(found->second->registration,
                                        identity)) {
            return false;
        }
        found->second->terminal_success = false;
        found->second->terminal_decision_set = true;
        found->second->terminal_error_code = error_code;
        found->second->stage = kRegistrationTerminalPending;
        PendingAuctionOperation* const operation = found->second;
        if (!MoveOperationToDeferredLocked(pending, found)) {
            // A map collision cannot revoke ownership already established by
            // the active terminal lane.  Keep it there and let the same
            // game-thread resume path retry rollback and client delivery.
            std::map<int, PendingAuctionOperation*>::iterator retained =
                pending.find(operation->route_uid);
            if (retained == pending.end() || retained->second != operation ||
                operation->stage != kRegistrationTerminalPending ||
                !operation->terminal_decision_set) {
                return false;
            }
        }
    }
    static_cast<void>(ResumeDeferredOperationInternal(user));
    // True means the terminal owner accepted responsibility, not that every
    // compensating backend/client operation completed synchronously.
    return true;
}

bool BeginNormalBidding(CUser* user, const BiddingIdentity& identity) {
    if (!user || identity.payment_type != 0u || identity.bid_value == 0u) {
        return false;
    }
    if (!ResumeDeferredOperationInternal(user)) {
        return false;
    }
    PendingAuctionOperation* const operation =
        NewOperation(user, kNormalBiddingCommit);
    AuctionInventoryReservation* const reservation =
        new (std::nothrow) AuctionInventoryReservation;
    if (!operation || !reservation ||
        !reservation->PrepareMoney(user, identity.bid_value, 26)) {
        delete reservation;
        delete operation;
        return false;
    }
    operation->bidding = identity;
    operation->reservation = reservation;
    if (!InsertOperation(user, operation)) {
        delete operation;
        return false;
    }
    bool committed = false;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found != pending.end() && found->second == operation &&
            found->second->stage == kNormalBiddingCommit &&
            IsOwner(*found->second, user)) {
            committed = reservation->Commit();
            if (!committed) {
                pending.erase(found);
            }
        }
    }
    if (!committed) {
        delete operation;
    }
    return committed;
}

bool BeginPointBiddingOwnerQuery(CUser* user,
                                const BiddingIdentity& identity) {
    if (!user || identity.payment_type != 1u || identity.bid_value == 0u) {
        return false;
    }
    if (!ResumeDeferredOperationInternal(user)) {
        return false;
    }
    PendingAuctionOperation* const operation =
        NewOperation(user, kPointBiddingOwnerQuery);
    if (!operation) {
        return false;
    }
    operation->bidding = identity;
    if (!InsertOperation(user, operation)) {
        delete operation;
        return false;
    }
    return true;
}

bool PreparePointBiddingPurchases(
    CUser* user,
    const BiddingIdentity& identity,
    int billing_context,
    bool is_vip,
    int tax_divisor) {
    if (!user || identity.payment_type != 1u || identity.bid_value == 0u ||
        !GlobalData::s_pItemVendingMachine) {
        return false;
    }

    PendingAuctionOperation* operation = 0;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found == pending.end() ||
            found->second->stage != kPointBiddingCommit ||
            !IsOwner(*found->second, user) ||
            !BiddingIdentityEquals(found->second->bidding, identity) ||
            found->second->point_purchases_attached) {
            return false;
        }
        operation = found->second;
        operation->point_purchases.bid_cera =
            static_cast<int32_t>(identity.bid_value);
        operation->point_purchases.auction_key_low =
            ReadKeyPart(identity.registration_key);
        operation->point_purchases.auction_key_high =
            ReadKeyPart(identity.registration_key + 4u);
        operation->point_purchases.auction_tax = 0;
        operation->point_purchases.primary_transaction.init();
        operation->point_purchases.secondary_transaction.init();
        operation->point_purchases_attached = true;
        operation->point_purchases_finished = false;
        operation->point_cleanup_only = false;
        operation->stage = kPointBiddingBillingPrepare;
    }

    // The external purchase writes directly into the stable pending owner.
    // Even a partial purchase followed by an internal cancel failure cannot
    // leave the only live transaction id in a caller stack frame.
    const bool purchased =
        GlobalData::s_pItemVendingMachine->BuyAuctionItem(
            user,
            operation->point_purchases,
            billing_context,
            is_vip,
            tax_divisor);

    bool stable_owner = false;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found != pending.end() && found->second == operation &&
            found->second->stage == kPointBiddingBillingPrepare &&
            IsOwner(*found->second, user) &&
            BiddingIdentityEquals(found->second->bidding, identity) &&
            found->second->point_purchases_attached) {
            found->second->stage = kPointBiddingCommit;
            stable_owner = true;
        }
    }

    const bool primary_live =
        operation->point_purchases.primary_transaction.transaction_id != 0u;
    const bool secondary_live =
        operation->point_purchases.secondary_transaction.transaction_id != 0u;
    if (!IsPointBillingReturnOwned(stable_owner,
                                   primary_live,
                                   secondary_live)) {
        // kPointBiddingBillingPrepare itself remains an occupied pending lane;
        // do not clear either handle.  A later owner/session recovery can
        // terminalize and cancel the exact stored pair.
        return false;
    }
    return purchased && stable_owner;
}

bool AttachPointBiddingPurchases(
    CUser* user,
    const BiddingIdentity& identity,
    ItemVendingMachine::AuctionNeedInfo& purchases) {
    if (!user || identity.payment_type != 1u ||
        purchases.bid_cera != static_cast<int32_t>(identity.bid_value) ||
        purchases.auction_key_low != ReadKeyPart(identity.registration_key) ||
        purchases.auction_key_high !=
            ReadKeyPart(identity.registration_key + 4u) ||
        !auction_billing::HasPreparedAuctionPurchases(purchases)) {
        return false;
    }

    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(user->GetUID());
    if (found == pending.end() ||
        found->second->stage != kPointBiddingCommit ||
        !IsOwner(*found->second, user) ||
        !BiddingIdentityEquals(found->second->bidding, identity) ||
        found->second->point_purchases_attached) {
        return false;
    }

    found->second->point_purchases = purchases;
    found->second->point_purchases_attached = true;
    found->second->point_purchases_finished = false;
    purchases.primary_transaction.init();
    purchases.secondary_transaction.init();
    // PrePayInfo is a compatibility mirror, not the owner.  If its manager is
    // temporarily unavailable the pending lane still retains both handles;
    // the readiness gate recreates and verifies the mirror before service IO.
    static_cast<void>(ValidatePointBiddingPrePay(*found->second));
    return true;
}

bool RetainPointBiddingCleanup(
    CUser* user,
    const BiddingIdentity& identity,
    ItemVendingMachine::AuctionNeedInfo& purchases,
    uint8_t error_code) {
    if (!user || identity.payment_type != 1u ||
        purchases.bid_cera != static_cast<int32_t>(identity.bid_value) ||
        purchases.auction_key_low != ReadKeyPart(identity.registration_key) ||
        purchases.auction_key_high !=
            ReadKeyPart(identity.registration_key + 4u) ||
        !auction_billing::HasPreparedAuctionPurchases(purchases)) {
        return false;
    }

    PendingAuctionOperation* fresh =
        NewOperation(user, kBiddingTerminalPending);
    if (fresh) {
        fresh->bidding = identity;
    }
    bool retained = false;
    bool orphan_cleanup = false;
    {
        MutexGuard lock(&AuctionTransactionMutex());
        PendingAuctionOperation* operation = 0;
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator active =
            pending.find(user->GetUID());
        if (active != pending.end() &&
            IsOwner(*active->second, user) &&
            BiddingIdentityEquals(active->second->bidding, identity) &&
            !active->second->point_purchases_attached) {
            operation = active->second;
        } else if (active == pending.end() && fresh &&
                   BlockedAuctionRouteOperations().find(user->GetUID()) ==
                       BlockedAuctionRouteOperations().end() &&
                   DeferredAuctionOperations().find(OwnerKey(user)) ==
                       DeferredAuctionOperations().end()) {
            operation = fresh;
            fresh = 0;
            pending[user->GetUID()] = operation;
        }
        if (operation) {
            operation->point_purchases = purchases;
            operation->point_purchases_attached = true;
            operation->point_purchases_finished = false;
            operation->point_cleanup_only = true;
            operation->terminal_success = false;
            operation->terminal_decision_set = true;
            operation->terminal_error_code = error_code;
            operation->stage = kBiddingTerminalPending;
            purchases.primary_transaction.init();
            purchases.secondary_transaction.init();
            retained = MoveOperationToDeferredLocked(
                pending, pending.find(operation->route_uid));
            // Even if a map collision prevents the move, the active terminal
            // lane already owns both handles and Resume can finish it there.
            if (!retained) {
                retained = pending.find(operation->route_uid) !=
                               pending.end() &&
                           pending.find(operation->route_uid)->second ==
                               operation;
            }
        } else if (fresh) {
            // Do not let an unexpected stage/UID collision return live Cera
            // transactions to a stack local.  An independent stable-owner
            // cleanup saga cancels them before any later auction command can
            // proceed, without overwriting the unrelated active lane.
            fresh->point_purchases = purchases;
            fresh->point_purchases_attached = true;
            fresh->point_purchases_finished = false;
            fresh->point_cleanup_only = true;
            fresh->terminal_success = false;
            fresh->terminal_decision_set = true;
            fresh->terminal_error_code = error_code;
            fresh->stage = kBiddingTerminalPending;
            purchases.primary_transaction.init();
            purchases.secondary_transaction.init();
            OrphanedPointBillingCleanups().insert(
                std::make_pair(OwnerKey(*fresh), fresh));
            fresh = 0;
            retained = true;
            orphan_cleanup = true;
        }
    }
    delete fresh;
    if (!retained) {
        return false;
    }
    // Ownership transfer is the API success condition.  A failed immediate
    // cancellation/response remains in the terminal saga and is retried by
    // the next game-thread auction entry.
    static_cast<void>(orphan_cleanup);
    static_cast<void>(ResumeDeferredOperationInternal(user));
    return true;
}

bool IsPointBiddingPreparedForService(CUser* user,
                                      const BiddingIdentity& identity) {
    if (!user || identity.payment_type != 1u) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(user->GetUID());
    return found != pending.end() &&
           found->second->stage == kPointBiddingCommit &&
           IsOwner(*found->second, user) &&
           BiddingIdentityEquals(found->second->bidding, identity) &&
           found->second->point_purchases_attached &&
           ValidatePointBiddingPrePay(*found->second);
}

Resolution AdvancePointBiddingOwnerQuery(CUser* user,
                                         uint32_t key_low,
                                         uint32_t key_high,
                                         uint32_t bid_value,
                                         uint32_t item_index_value,
                                         BiddingIdentity* identity) {
    if (!user || !identity) {
        return RESOLUTION_NO_MATCH;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(user->GetUID());
    if (found == pending.end() ||
        found->second->stage != kPointBiddingOwnerQuery) {
        return RESOLUTION_NO_MATCH;
    }
    PendingAuctionOperation& operation = *found->second;
    if (!IsOwner(operation, user)) {
        return RESOLUTION_MATCHED_OTHER_OWNER;
    }
    if (ReadKeyPart(operation.bidding.registration_key) != key_low ||
        ReadKeyPart(operation.bidding.registration_key + 4u) != key_high ||
        operation.bidding.bid_value != bid_value ||
        (operation.bidding.item_index_present
             ? operation.bidding.item_index != item_index_value
             : item_index_value != 0u)) {
        return RESOLUTION_NO_MATCH;
    }
    operation.stage = kPointBiddingCommit;
    *identity = operation.bidding;
    return RESOLUTION_MATCHED_OWNER;
}

bool CancelBidding(CUser* user,
                   const BiddingIdentity& identity,
                   uint8_t error_code) {
    if (!user || identity.payment_type > 1u) {
        return false;
    }
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(user->GetUID());
        if (found == pending.end() || !IsOwner(*found->second, user) ||
            !BiddingIdentityEquals(found->second->bidding, identity)) {
            return false;
        }
        const PendingStage expected_stage = identity.payment_type == 1u
            ? kPointBiddingCommit
            : kNormalBiddingCommit;
        if (found->second->stage != expected_stage &&
            !(identity.payment_type == 1u &&
              (found->second->stage == kPointBiddingOwnerQuery ||
               found->second->stage == kPointBiddingBillingPrepare ||
               found->second->stage == kPointBiddingBillingTerminal))) {
            return false;
        }
        found->second->terminal_success = false;
        found->second->terminal_decision_set = true;
        found->second->terminal_error_code = error_code;
        found->second->stage = kBiddingTerminalPending;
        if (identity.payment_type == 1u &&
            !found->second->point_purchases_attached) {
            found->second->point_purchases_finished = true;
        }
        if (!MoveOperationToDeferredLocked(pending, found)) {
            return false;
        }
    }
    return ResumeDeferredOperationInternal(user);
}

bool IsRegistrationReplyDeliverable(int route_uid, uint8_t payment_type) {
    if (payment_type > 1u) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(route_uid);
    return found != pending.end() &&
           found->second->stage == kRegistrationCommit &&
           found->second->registration.payment_type == payment_type;
}

bool IsRegistrationQueryReplyDeliverable(
    int route_uid,
    const AuctionResultAskRegistedItemNumPayload& response) {
    if (response.payment_type > 1u) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(route_uid);
    return found != pending.end() &&
           found->second->stage == kRegistrationQuery &&
           found->second->character_no ==
               static_cast<uint32_t>(response.charac_no) &&
           RegistrationResponseMatches(found->second->registration,
                                       response);
}

bool DrainUndeliverableRegistrationQuery(
    int route_uid,
    const AuctionResultAskRegistedItemNumPayload& response) {
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(route_uid);
        if (found == pending.end() ||
            found->second->stage != kRegistrationQuery ||
            found->second->character_no !=
                static_cast<uint32_t>(response.charac_no) ||
            !RegistrationResponseMatches(found->second->registration,
                                         response)) {
            return false;
        }
        found->second->terminal_success = false;
        found->second->terminal_decision_set = true;
        found->second->terminal_error_code = 140u;
        found->second->stage = kRegistrationTerminalPending;
        if (!MoveOperationToDeferredLocked(pending, found)) {
            return false;
        }
    }
    return true;
}

bool IsPointOwnerReplyDeliverable(int route_uid,
                                  uint32_t key_low,
                                  uint32_t key_high,
                                  uint32_t bid_value,
                                  uint32_t item_index_value) {
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(route_uid);
    return found != pending.end() &&
           found->second->stage == kPointBiddingOwnerQuery &&
           found->second->bidding.bid_value == bid_value &&
           (found->second->bidding.item_index_present
                ? found->second->bidding.item_index == item_index_value
                : item_index_value == 0u) &&
           ReadKeyPart(found->second->bidding.registration_key) == key_low &&
           ReadKeyPart(found->second->bidding.registration_key + 4u) ==
               key_high;
}

bool DrainUndeliverablePointOwnerReply(int route_uid,
                                       uint32_t key_low,
                                       uint32_t key_high,
                                       uint32_t bid_value,
                                       uint32_t item_index_value) {
    {
        MutexGuard lock(&AuctionTransactionMutex());
        std::map<int, PendingAuctionOperation*>& pending =
            PendingAuctionOperations();
        std::map<int, PendingAuctionOperation*>::iterator found =
            pending.find(route_uid);
        if (found == pending.end() ||
            found->second->stage != kPointBiddingOwnerQuery ||
            found->second->bidding.bid_value != bid_value ||
            (found->second->bidding.item_index_present
                 ? found->second->bidding.item_index != item_index_value
                 : item_index_value != 0u) ||
            ReadKeyPart(found->second->bidding.registration_key) != key_low ||
            ReadKeyPart(found->second->bidding.registration_key + 4u) !=
                key_high) {
            return false;
        }
        found->second->terminal_success = false;
        found->second->terminal_decision_set = true;
        found->second->terminal_error_code = 140u;
        found->second->point_purchases_finished = true;
        found->second->stage = kBiddingTerminalPending;
        if (!MoveOperationToDeferredLocked(pending, found)) {
            return false;
        }
    }
    return true;
}

bool IsBiddingReplyDeliverable(int route_uid,
                               uint8_t payment_type,
                               uint32_t relay_key_low,
                               uint32_t relay_key_high,
                               int32_t requested_money) {
    if (payment_type > 1u || requested_money <= 0) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(route_uid);
    if (found == pending.end() ||
        (found->second->stage != (payment_type == 1u
                                      ? kPointBiddingCommit
                                      : kNormalBiddingCommit) &&
         !(payment_type == 1u &&
           found->second->stage == kPointBiddingBillingTerminal))) {
        return false;
    }
    const BiddingIdentity& expected = found->second->bidding;
    return expected.payment_type == payment_type &&
           expected.bid_value == static_cast<uint32_t>(requested_money) &&
           ReadKeyPart(expected.registration_key) == relay_key_low &&
           ReadKeyPart(expected.registration_key + 4u) == relay_key_high;
}

bool DrainUndeliverableRegistration(int route_uid,
                                    int32_t character_no,
                                    uint8_t payment_type,
                                    uint8_t error_code,
                                    bool service_success) {
    if (payment_type > 1u) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(route_uid);
    if (found == pending.end()) {
        std::map<int, PendingAuctionOperation*>& blocked =
            BlockedAuctionRouteOperations();
        std::map<int, PendingAuctionOperation*>::iterator duplicate =
            blocked.find(route_uid);
        if (duplicate == blocked.end() || !duplicate->second) {
            return false;
        }
        const PendingAuctionOperation& operation = *duplicate->second;
        return operation.character_no ==
                   static_cast<uint32_t>(character_no) &&
               operation.stage == kRegistrationTerminalPending &&
               operation.registration.payment_type == payment_type &&
               operation.terminal_decision_set &&
               operation.terminal_success == service_success &&
               operation.terminal_error_code == error_code;
    }
    if (found == pending.end() ||
        (found->second->stage != kRegistrationCommit &&
         found->second->stage != kRegistrationTerminalPending) ||
        found->second->character_no !=
            static_cast<uint32_t>(character_no) ||
        found->second->registration.payment_type != payment_type ||
        (found->second->terminal_decision_set &&
         (found->second->terminal_success != service_success ||
          found->second->terminal_error_code != error_code))) {
        return false;
    }
    found->second->terminal_success = service_success;
    found->second->terminal_decision_set = true;
    found->second->terminal_error_code = error_code;
    found->second->stage = kRegistrationTerminalPending;
    return MoveOperationToDeferredLocked(pending, found);
}

bool DrainUndeliverableBidding(int route_uid,
                              int32_t character_no,
                              uint8_t payment_type,
                              uint32_t relay_key_low,
                              uint32_t relay_key_high,
                              int32_t requested_money,
                              uint8_t error_code,
                              bool service_success) {
    if (payment_type > 1u || requested_money <= 0) {
        return false;
    }
    MutexGuard lock(&AuctionTransactionMutex());
    std::map<int, PendingAuctionOperation*>& pending =
        PendingAuctionOperations();
    std::map<int, PendingAuctionOperation*>::iterator found =
        pending.find(route_uid);
    if (found == pending.end()) {
        std::map<int, PendingAuctionOperation*>& blocked =
            BlockedAuctionRouteOperations();
        std::map<int, PendingAuctionOperation*>::iterator duplicate =
            blocked.find(route_uid);
        if (duplicate == blocked.end() || !duplicate->second) {
            return false;
        }
        const PendingAuctionOperation& operation = *duplicate->second;
        const BiddingIdentity& expected = operation.bidding;
        return operation.character_no ==
                   static_cast<uint32_t>(character_no) &&
               operation.stage == kBiddingTerminalPending &&
               expected.payment_type == payment_type &&
               expected.bid_value ==
                   static_cast<uint32_t>(requested_money) &&
               ReadKeyPart(expected.registration_key) == relay_key_low &&
               ReadKeyPart(expected.registration_key + 4u) ==
                   relay_key_high &&
               operation.terminal_decision_set &&
               operation.terminal_success == service_success &&
               operation.terminal_error_code == error_code;
    }
    if (found == pending.end() ||
        (found->second->stage != kNormalBiddingCommit &&
         found->second->stage != kPointBiddingCommit &&
         found->second->stage != kPointBiddingBillingTerminal &&
         found->second->stage != kBiddingTerminalPending)) {
        return false;
    }
    const BiddingIdentity& expected = found->second->bidding;
    if (expected.payment_type != payment_type ||
        found->second->character_no !=
            static_cast<uint32_t>(character_no) ||
        expected.bid_value != static_cast<uint32_t>(requested_money) ||
        ReadKeyPart(expected.registration_key) != relay_key_low ||
        ReadKeyPart(expected.registration_key + 4u) != relay_key_high ||
        (found->second->terminal_decision_set &&
         (found->second->terminal_success != service_success ||
          found->second->terminal_error_code != error_code))) {
        return false;
    }
    found->second->terminal_success = service_success;
    found->second->terminal_decision_set = true;
    found->second->terminal_error_code = error_code;
    found->second->stage = kBiddingTerminalPending;
    return MoveOperationToDeferredLocked(pending, found);
}

}  // namespace auction_transaction
}  // namespace oldsrv
