#ifndef OLD_GAME_APPEARANCE_AVATAR_AVATAR_EMBLEM_TRANSACTION_H_
#define OLD_GAME_APPEARANCE_AVATAR_AVATAR_EMBLEM_TRANSACTION_H_

class CInventory;

namespace avatar_emblem_transaction {

// The callback must only transmit the already-finalized command response.  It
// must not persist inventory state, emit history/NOTI side effects, or take
// ownership of its context.
typedef bool (*SendPreparedResponse)(void* context);

enum PublishResult {
    kPublishAccepted = 0,
    kPublishCommitRejected,
    kPublishSendRejectedAndRolledBack,
    kPublishRollbackFailed,
};

// Publishes a prepared inventory mutation through the shared reversible CAS.
// A rejected send restores the exact pre-commit Avatar_Item pool pointers and
// all inventory bytes before this function returns.
PublishResult PublishPreparedMutation(
    CInventory& inventory,
    const CInventory& expected,
    const CInventory& desired,
    SendPreparedResponse send_response,
    void* send_context);

}  // namespace avatar_emblem_transaction

#endif  // OLD_GAME_APPEARANCE_AVATAR_AVATAR_EMBLEM_TRANSACTION_H_
