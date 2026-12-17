#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_WRITE_TRANSACTION_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_WRITE_TRANSACTION_H_

#include <stddef.h>
#include <stdint.h>

namespace oldsrv {
namespace guild_board_write_transaction {

enum {
    kPendingReplyTimeoutSeconds = 30,
};

// The guild service does not return an explicit request nonce.  The sidecar
// therefore binds the only identities proven at the game-server boundary:
// the CUser instance, recyclable route UID, account, selected character,
// guild, login tick and server group.  The structure is value-only so the
// journal never dereferences a CUser after the caller releases it.
struct SessionIdentity {
    SessionIdentity();

    uintptr_t user_instance;
    int route_uid;
    int unique_id;
    int server_group;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t guild_key;
    int login_time;
    int login_tick;
};

enum BeginResult {
    BEGIN_INVALID_IDENTITY = 0,
    BEGIN_ACCEPTED = 1,
    BEGIN_ALREADY_PENDING = 2,
};

enum ConsumeResult {
    CONSUME_NO_PENDING = 0,
    CONSUME_MATCHED = 1,
    CONSUME_IDENTITY_MISMATCH = 2,
    CONSUME_EXPIRED = 3,
};

struct PendingView {
    PendingView();

    SessionIdentity identity;
    uint64_t local_generation;
    uint32_t started_at;
    int send_result;
    bool send_result_observed;
};

// Begin is the linearization point immediately before SendGuildBoardWrite.
// Only one request may be in flight for a routed user.  Expired records are
// removed before insertion, and every operation is serialized by the journal
// mutex.
BeginResult Begin(const SessionIdentity& identity, uint32_t now_seconds);

// The transport returns bytes written, zero for a queued/EAGAIN flush, and -1
// for several pre/post-append failures.  Record the value for audit without
// fabricating a terminal client outcome from an ambiguous return.
bool RecordSendResult(const SessionIdentity& identity, int send_result);

// Atomically validates and consumes one terminal 9006 reply.  A second call is
// rejected, as are unsolicited, expired, cross-character, cross-guild and
// recycled-session replies.
ConsumeResult Consume(const SessionIdentity& current_identity,
                      uint32_t reply_charac_no,
                      uint32_t now_seconds,
                      PendingView* consumed);

// Cancels only a prepared request for which SendGuildBoardWrite was not called.
// Production currently performs every manager/proxy/socket/capacity check
// before Begin, but this explicit rollback keeps exceptional owner paths safe.
bool CancelBeforeSend(const SessionIdentity& identity);

// Removes timed-out records.  Callers invoke this opportunistically on request
// and reply paths; no CUser pointer is dereferenced during cleanup.
size_t Expire(uint32_t now_seconds);

// Lifecycle hook for a future/available disconnect owner.  Identity mismatch
// is fail-closed even without the hook; this function provides immediate
// bounded cleanup when the caller can prove the disconnecting session.
bool ClearSession(const SessionIdentity& identity);

}  // namespace guild_board_write_transaction
}  // namespace oldsrv

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_BOARD_WRITE_TRANSACTION_H_
