#include "old_game/economy/mall/auction_transaction_state_policy.h"

namespace oldsrv {
namespace auction_transaction {

bool IsRegistrationReadyForService(bool compensator_owned,
                                   bool local_commit_applied,
                                   bool terminal_decision_set) {
    return compensator_owned && local_commit_applied &&
           !terminal_decision_set;
}

bool IsPointBillingReturnOwned(bool stable_owner_installed,
                               bool primary_handle_live,
                               bool secondary_handle_live) {
    return stable_owner_installed ||
           (!primary_handle_live && !secondary_handle_live);
}

}  // namespace auction_transaction
}  // namespace oldsrv
