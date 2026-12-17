#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_PENDING_TRANSACTION_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_PENDING_TRANSACTION_H_

#include <stdint.h>

#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/mall/auction_public_values.h"
#include "old_game/economy/mall/auction_transaction_state_policy.h"
#include "old_game/economy/trade/item_vending_machine_auction_runtime.h"

class CUser;
struct AuctionResultAskRegistedItemNumPayload;

namespace oldsrv {
namespace auction_transaction {

enum Resolution {
    RESOLUTION_NO_MATCH = 0,
    RESOLUTION_MATCHED_OWNER = 1,
    RESOLUTION_MATCHED_OTHER_OWNER = 2,
    RESOLUTION_ROLLBACK_FAILED = 3,
};

struct RegistrationIdentity {
    RegistrationIdentity();

    uint8_t payment_type;
    uint8_t item_space;
    uint16_t item_slot;
    uint32_t item_index;
    uint32_t item_count;
    int32_t starting_bid_total;
    int32_t buyout_total;
    int32_t unit_buyout_value;
    uint32_t registration_duration_hours;
    bool category_present;
    ROI_Category category;
};

struct RegistrationReservationPlan {
    RegistrationReservationPlan();

    int inventory_type;
    int item_slot;
    int item_count;
    unsigned int registration_fee;
    int money_reason;
    bool virtual_item;
    bool avatar_item;
    bool creature_item;
    Inven_Item item;
};

struct BiddingIdentity {
    BiddingIdentity();

    uint8_t payment_type;
    uint8_t registration_key[8];
    uint32_t bid_value;
    bool item_index_present;
    uint32_t item_index;
    uint8_t source_character_name[13];
};

// A recyclable route UID may own exactly one auction mutation lane.  Query
// and final-commit stages remain distinct so a duplicate phase-1 response
// can never repeat inventory deletion, and a duplicate final response can
// never repeat a refund or billing confirmation.
bool BeginRegistrationQuery(CUser* user,
                            const RegistrationIdentity& identity);
void CancelRegistrationQuery(CUser* user,
                             const RegistrationIdentity& identity);
Resolution ResolveRegistrationQuery(
    CUser* user,
    const AuctionResultAskRegistedItemNumPayload& response,
    RegistrationIdentity* identity);

// BeginRegistrationCommit prepares and conditionally commits the complete
// inventory image before the service send.  Cancel is the synchronous
// SendPacket-failure compensator.  Resolve publishes effects only on success
// or restores the exact reserved image on failure.
bool BeginRegistrationCommit(CUser* user,
                             const RegistrationIdentity& identity,
                             const RegistrationReservationPlan& plan);
bool CancelRegistrationCommit(CUser* user,
                              const RegistrationIdentity& identity,
                              uint8_t error_code);

// Normal bidding reserves gold transactionally.  Point bidding begins with
// the owner/VIP query and advances only when its exact key and amount return.
bool BeginNormalBidding(CUser* user, const BiddingIdentity& identity);
bool BeginPointBiddingOwnerQuery(CUser* user,
                                const BiddingIdentity& identity);
// Performs both external billing prepares directly in the already-owned
// pending record.  No live transaction is ever first owned by caller stack
// storage, including partial-purchase and rollback-failure windows.
bool PreparePointBiddingPurchases(
    CUser* user,
    const BiddingIdentity& identity,
    int billing_context,
    bool is_vip,
    int tax_divisor);
// Transfers every prepared point-auction billing handle into the pending
// operation.  The caller's record is cleared on success, so exactly one
// owner remains responsible for confirm/cancel retries.
bool AttachPointBiddingPurchases(
    CUser* user,
    const BiddingIdentity& identity,
    ItemVendingMachine::AuctionNeedInfo& purchases);
bool RetainPointBiddingCleanup(
    CUser* user,
    const BiddingIdentity& identity,
    ItemVendingMachine::AuctionNeedInfo& purchases,
    uint8_t error_code);
bool IsPointBiddingPreparedForService(CUser* user,
                                      const BiddingIdentity& identity);
bool ResumeDeferredAuctionOperation(CUser* user);
Resolution AdvancePointBiddingOwnerQuery(CUser* user,
                                         uint32_t key_low,
                                         uint32_t key_high,
                                         uint32_t bid_value,
                                         uint32_t item_index_value,
                                         BiddingIdentity* identity);
bool CancelBidding(CUser* user,
                   const BiddingIdentity& identity,
                   uint8_t error_code);

// The service bridge checks the live route owner before enqueueing a reply.
// A false result means the reply must be drained into the stable owner-keyed
// deferred saga instead of being delivered to a recycled CUser session.
bool IsRegistrationReplyDeliverable(int route_uid, uint8_t payment_type);
bool IsRegistrationQueryReplyDeliverable(
    int route_uid,
    const AuctionResultAskRegistedItemNumPayload& response);
bool DrainUndeliverableRegistrationQuery(
    int route_uid,
    const AuctionResultAskRegistedItemNumPayload& response);
bool IsPointOwnerReplyDeliverable(int route_uid,
                                  uint32_t key_low,
                                  uint32_t key_high,
                                  uint32_t bid_value,
                                  uint32_t item_index_value);
bool DrainUndeliverablePointOwnerReply(int route_uid,
                                       uint32_t key_low,
                                       uint32_t key_high,
                                       uint32_t bid_value,
                                       uint32_t item_index_value);
bool IsBiddingReplyDeliverable(int route_uid,
                               uint8_t payment_type,
                               uint32_t relay_key_low,
                               uint32_t relay_key_high,
                               int32_t requested_money);

// Exact malformed/undeliverable replies can consume a stale lane without
// dereferencing a recycled CUser.  The remote protocol has no generation
// nonce; callers must still validate the full typed payload before draining.
bool DrainUndeliverableRegistration(int route_uid,
                                    int32_t character_no,
                                    uint8_t payment_type,
                                    uint8_t error_code,
                                    bool service_success);
bool DrainUndeliverableBidding(int route_uid,
                              int32_t character_no,
                              uint8_t payment_type,
                              uint32_t relay_key_low,
                              uint32_t relay_key_high,
                              int32_t requested_money,
                              uint8_t error_code,
                              bool service_success);

}  // namespace auction_transaction
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_PENDING_TRANSACTION_H_
