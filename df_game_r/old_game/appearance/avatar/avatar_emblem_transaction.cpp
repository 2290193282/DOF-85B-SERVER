#include "old_game/appearance/avatar/avatar_emblem_transaction.h"

#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"

namespace avatar_emblem_transaction {

PublishResult PublishPreparedMutation(
    CInventory& inventory,
    const CInventory& expected,
    const CInventory& desired,
    SendPreparedResponse send_response,
    void* send_context) {
    if (!send_response) {
        return kPublishCommitRejected;
    }

    WongWork::CAvatarItemMgr replaced_avatar_manager;
    if (!inventory.commit_transaction_state_reversible(
            expected, desired, replaced_avatar_manager)) {
        return kPublishCommitRejected;
    }
    if (send_response(send_context)) {
        return kPublishAccepted;
    }
    if (inventory.rollback_transaction_state(
            desired, expected, replaced_avatar_manager)) {
        return kPublishSendRejectedAndRolledBack;
    }
    return kPublishRollbackFailed;
}

}  // namespace avatar_emblem_transaction
