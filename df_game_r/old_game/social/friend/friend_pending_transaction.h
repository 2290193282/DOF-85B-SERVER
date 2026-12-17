#ifndef OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_PENDING_TRANSACTION_H_
#define OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_PENDING_TRANSACTION_H_

#include <stddef.h>
#include <stdint.h>

class CUser;

namespace oldsrv {
namespace friend_transaction {

enum PendingStage {
    PENDING_ADD_DATABASE = 1,
    PENDING_ADD_MONITOR = 2,
    PENDING_REMOVE_MONITOR = 3,
};

enum Resolution {
    RESOLUTION_NO_MATCH = 0,
    RESOLUTION_MATCHED_OWNER = 1,
    RESOLUTION_MATCHED_OTHER_OWNER = 2,
};

// The DB and monitor envelopes route by a recyclable game UID and carry no
// request nonce.  Keep exactly one in-flight friend operation per UID and
// bind it to the account, selected character and exact encoded candidate.
bool Begin(CUser* user,
           PendingStage stage,
           const char* candidate,
           size_t candidate_length);

void Cancel(CUser* user,
            PendingStage stage,
            const char* candidate,
            size_t candidate_length);

// Used only when a malformed internal reply has no trustworthy candidate.
// It can clear the current owner's own lane, never a recycled UID's old lane.
bool CancelOwnedStage(CUser* user, PendingStage stage);

// DB830 success advances ADD_DATABASE -> ADD_MONITOR atomically.  A DB error
// consumes the lane.  A matching reply delivered to a recycled UID also
// consumes the old lane but returns MATCHED_OTHER_OWNER, preventing progress.
Resolution ResolveAddDatabase(CUser* user,
                              const char* candidate,
                              size_t candidate_length,
                              bool advance_to_monitor);

// Authoritative 0x0672/0x0674 results always consume their matching lane.
// requester_charac_no is checked against the original owner independently of
// whatever character currently occupies the routing UID.
Resolution ResolveMonitor(CUser* user,
                          PendingStage stage,
                          uint32_t requester_charac_no,
                          const char* candidate,
                          size_t candidate_length);

// Monitor error envelopes do not require the fixed name bytes to be valid.
// One lane per UID plus the original requester character is sufficient to
// consume the authoritative error without authorizing another operation.
Resolution ResolveMonitorError(CUser* user,
                               PendingStage stage,
                               uint32_t requester_charac_no);

// Drain a complete authoritative reply that cannot be delivered to its Inter
// receiver (missing user, dispatch-stream allocation failure, or queue
// rejection).  Successful monitor replies still require the exact candidate;
// monitor error replies use the unique lane plus original requester character.
bool DrainUndeliverableReply(int inter_signal,
                             int route_uid,
                             const char* payload,
                             int payload_size);

// InterDispatcher normally drops user-routed replies when the slot has no
// CUser.  Keep the call-site name explicit while sharing the same exact-reply
// drain contract used by upstream queue failures.
bool DrainMissingUserReply(int inter_signal,
                           int route_uid,
                           const char* payload,
                           int payload_size);

}  // namespace friend_transaction
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_FRIEND_FRIEND_PENDING_TRANSACTION_H_
