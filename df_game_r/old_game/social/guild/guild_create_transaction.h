#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_CREATE_TRANSACTION_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_CREATE_TRANSACTION_H_

#include <stddef.h>
#include <stdint.h>

class CUser;

namespace oldsrv {
namespace guild_create_transaction {

// The journal deliberately lives outside CUser so the restored i386 class ABI
// is unchanged.  It binds the recyclable route UID to the account/character
// owner and keeps economic effects retryable until an authoritative result is
// observed.
enum GuildCreateTransactionState {
    GUILD_CREATE_TRANSACTION_PREPARED = 1,
    GUILD_CREATE_TRANSACTION_DEBITED = 2,
    GUILD_CREATE_TRANSACTION_REQUEST_ATTEMPTED = 3,
    GUILD_CREATE_TRANSACTION_AWAITING_RESULT = 4,
    GUILD_CREATE_TRANSACTION_AWAITING_KEY = 5,
    GUILD_CREATE_TRANSACTION_REFUND_PENDING = 6,
    GUILD_CREATE_TRANSACTION_REFUND_COMPLETE = 7,
    GUILD_CREATE_TRANSACTION_SUCCESS_CONFIRMED = 8,
    GUILD_CREATE_TRANSACTION_RECONCILE_REQUIRED = 9,
    GUILD_CREATE_TRANSACTION_CONFLICT = 10
};

enum GuildCreateObservation {
    GUILD_CREATE_OBSERVATION_NO_MATCH = 0,
    GUILD_CREATE_OBSERVATION_MATCHED = 1,
    // The UID belongs to a completed/older create journal.  Callers must drain
    // create-only replies instead of applying them to a recycled live user.
    GUILD_CREATE_OBSERVATION_STALE_ROUTE = 2
};

struct GuildCreateTransactionView {
    GuildCreateTransactionView();

    int route_uid;
    int server_group;
    uint32_t account_id;
    uint32_t charac_no;
    int charged_money;
    int refund_remaining;
    int previous_create_right;
    uint32_t guild_key;
    int result_code;
    GuildCreateTransactionState state;
    bool result_observed;
    bool key_observed;
    bool command_result_delivered;
    bool key_synchronized;
    bool confirmation_observed;
    bool confirmation_notification_delivered;
    bool confirmation_history_delivered;
    bool confirmation_delivered;
    bool money_update_pending;
    bool remote_reply_possible;
    char guild_name[23];
};

// Serializes the short external publication phase (CMD68, NOTI71 and history)
// after a typed outcome has been journaled.  It is separate from the journal
// mutex and therefore never holds journal state across CUser calls.
class GuildCreatePublicationGuard {
public:
    GuildCreatePublicationGuard();
    ~GuildCreatePublicationGuard();

private:
    GuildCreatePublicationGuard(const GuildCreatePublicationGuard&);
    GuildCreatePublicationGuard& operator=(
        const GuildCreatePublicationGuard&);
};

bool HasPendingDebit(CUser* user);
bool Prepare(CUser* user,
             int charged_money,
             int previous_create_right,
             const char* guild_name,
             size_t guild_name_length);
bool CancelPrepared(CUser* user);
bool MarkDebited(CUser* user);
bool MarkDebitCommitUncertain(CUser* user);
bool MarkRequestAttempted(CUser* user);
bool MarkRequestAcceptedOrUncertain(CUser* user);
bool MarkDefiniteSendRejected(CUser* user);

// Parse and record the complete typed guild-server frames before any live-user
// state checks.  Signals 97, 98 and 237 own 0x040B, 0x040C and 0x043F.
GuildCreateObservation ObserveServerReply(int inter_signal,
                                          int route_uid,
                                          const char* payload,
                                          int payload_size);
bool IsReplyRouteOwnedByUser(CUser* user,
                             int route_uid,
                             uint32_t target_charac_no);
bool IsReplyRouteTracked(int route_uid);
bool DrainUndeliverableReply(int inter_signal,
                             int route_uid,
                             const char* payload,
                             int payload_size);
bool DrainMissingUserReply(int inter_signal,
                           int route_uid,
                           const char* payload,
                           int payload_size);

// External effects are claimed under the journal lock and applied after the
// lock is released.  A capped refund retains refund_remaining for retry.
bool Reconcile(CUser* user);
bool ReconcileDeferredResult(CUser* user);
bool MarkCommandResultDelivered(CUser* user,
                                uint32_t target_charac_no = 0);
bool MarkGuildKeySynchronized(CUser* user,
                              uint32_t guild_key,
                              uint32_t target_charac_no = 0);
bool MarkGuildCreateProjectionConflict(CUser* user,
                                       uint32_t guild_key,
                                       uint32_t target_charac_no = 0);
bool GetGuildCreateConfirmationEffects(
    CUser* user,
    uint32_t guild_key,
    bool* notification_delivered,
    bool* history_delivered);
bool MarkGuildCreateNotificationDelivered(CUser* user,
                                           uint32_t guild_key);
bool MarkGuildCreateHistoryDelivered(CUser* user,
                                      uint32_t guild_key);
bool MarkGuildCreateConfirmationDelivered(CUser* user,
                                           uint32_t guild_key);
bool GetTransactionView(CUser* user, GuildCreateTransactionView* view);

// Age only changes an unresolved request into RECONCILE_REQUIRED.  It never
// refunds, erases, or replays a request because the provider has no nonce or
// create-status query.
void Tick();

enum GuildCreateDuplicateCheckField {
    GUILD_CREATE_DUPLICATE_CHECK_NAME = 0,
    GUILD_CREATE_DUPLICATE_CHECK_ADDRESS = 1
};

// DB_Q 0xEB/0xEC replies contain only a one-byte result, so the request side
// must keep one in-flight token per field.  The token also records the exact
// candidate; a delayed reply may validate only the unchanged candidate that
// originally produced it.
bool BeginDuplicateCheck(CUser* user,
                         GuildCreateDuplicateCheckField field,
                         const char* candidate,
                         size_t candidate_length);
void CancelDuplicateCheck(CUser* user,
                          GuildCreateDuplicateCheckField field,
                          const char* candidate);
bool ConsumeDuplicateCheck(CUser* user,
                           GuildCreateDuplicateCheckField field,
                           const char* current_candidate);
void ResetPendingDuplicateChecks(CUser* user);

}  // namespace guild_create_transaction
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_CREATE_TRANSACTION_H_
