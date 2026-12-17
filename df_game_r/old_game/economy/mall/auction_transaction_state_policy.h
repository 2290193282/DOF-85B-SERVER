#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_TRANSACTION_STATE_POLICY_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_TRANSACTION_STATE_POLICY_H_

namespace oldsrv {
namespace auction_transaction {

// The auction proxy may observe a registration only after the pending lane
// owns its compensator and the complete local expected->desired transition
// has succeeded.  A terminal decision closes the send window permanently.
bool IsRegistrationReadyForService(bool compensator_owned,
                                   bool local_commit_applied,
                                   bool terminal_decision_set);

// A billing path may return only when no external transaction is live or a
// stable pending owner already holds every live handle.  Stack-local scratch
// storage is deliberately not an ownership state.
bool IsPointBillingReturnOwned(bool stable_owner_installed,
                               bool primary_handle_live,
                               bool secondary_handle_live);

}  // namespace auction_transaction
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_TRANSACTION_STATE_POLICY_H_
