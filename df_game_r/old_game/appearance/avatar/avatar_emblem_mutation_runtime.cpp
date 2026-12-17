#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/db/avatar_aura/avatar_emblem_mutation_outbox.h"
#include "old_game/appearance/avatar/avatar_emblem_transaction.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/trace.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <ctime>
#include <map>
#include <new>

namespace avatar_emblem_mutation {
namespace {

struct PendingMutation {
    PendingMutation()
        : prepared_response(0), accepted_completion(0), destroy_context(0),
          completion_context(0), owner_user_idx(-1), account_id(0u),
          charac_no(0u), command_id(0u), error_code(0u), owns_inputs(false) {
        std::memset(&request_header, 0, sizeof(request_header));
    }

    ~PendingMutation() {
        if (!owns_inputs) return;
        delete prepared_response;
        if (destroy_context) destroy_context(completion_context);
    }

    bool Initialize(const CInventory& source_expected,
                    const CInventory& source_desired) {
        return expected.SetInventoryMemory(&expected_memory) &&
               desired.SetInventoryMemory(&desired_memory) &&
               expected.copy_transaction_state(source_expected) &&
               desired.copy_transaction_state(source_desired);
    }

    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    CInventory expected;
    CInventory desired;
    PacketBuf* prepared_response;
    AcceptedCompletion accepted_completion;
    DestroyCompletionContext destroy_context;
    void* completion_context;
    avatar_emblem_mutation_db::RequestHeader request_header;
    int owner_user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    uint16_t command_id;
    uint8_t error_code;
    bool owns_inputs;
};

typedef std::map<int, PendingMutation*> PendingByUser;
PendingByUser g_pending_mutations;
std::atomic<uint32_t> g_operation_sequence(1u);

uint32_t MakeProcessNonce() {
    const uint64_t ticks = static_cast<uint64_t>(
        std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const uintptr_t address = reinterpret_cast<uintptr_t>(
        &g_operation_sequence);
    uint32_t nonce = static_cast<uint32_t>(ticks) ^
                     static_cast<uint32_t>(ticks >> 32u) ^
                     static_cast<uint32_t>(address) ^
                     static_cast<uint32_t>(address >> 16u);
    return nonce == 0u ? 0xa5c39e71u : nonce;
}

const uint32_t g_process_nonce = MakeProcessNonce();

uint64_t AllocateOperationToken() {
    uint32_t sequence = g_operation_sequence.fetch_add(
        1u, std::memory_order_relaxed);
    if (sequence == 0u) {
        sequence = g_operation_sequence.fetch_add(
            1u, std::memory_order_relaxed);
    }
    const uint64_t epoch = static_cast<uint64_t>(std::time(0));
    // The odd multiplier is bijective over uint32 within one process.  The
    // high-resolution/address nonce prevents a crash/restart in the same
    // wall-clock second from reusing sequence 1 and accepting an old outbox
    // row as the new operation.
    const uint32_t process_unique_sequence =
        sequence * 0x9e3779b9u ^ g_process_nonce;
    return (epoch << 32u) |
           static_cast<uint64_t>(process_unique_sequence);
}

bool SameOnlineIdentity(CUser* user, const PendingMutation& pending) {
    return user && user->GetUID() == pending.owner_user_idx &&
           static_cast<uint32_t>(user->get_acc_id()) == pending.account_id &&
           static_cast<uint32_t>(user->getCurCharacNo()) ==
               pending.charac_no &&
           user->GetServerGroup() == pending.request_header.server_group;
}

bool SendPreparedResponse(void* raw_pending) {
    PendingMutation* const pending =
        static_cast<PendingMutation*>(raw_pending);
    CGameManager* const manager = G_CGameManager();
    CUser* const user = manager
        ? manager->getUser(pending ? pending->owner_user_idx : -1, 0) : 0;
    if (!pending || !pending->prepared_response ||
        !SameOnlineIdentity(user, *pending)) {
        return false;
    }
    try {
        PacketGuard response(pending->prepared_response);
        return user->Send(response) != 0;
    } catch (...) {
        // CUser::Send is an integer-return ABI and is not expected to throw;
        // retaining this boundary makes a foreign transport exception obey
        // the same exact rollback path as a false return.
        return false;
    }
}

void EraseAndDestroy(PendingByUser::iterator pending) {
    PendingMutation* const mutation = pending->second;
    g_pending_mutations.erase(pending);
    delete mutation;
}

void FailClosed(CUser* user) {
    if (!user) return;
    (void)user->lock4DataLoad();
    user->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
}

bool FillApplyRequest(
    const PendingMutation& pending,
    const DatabaseProjection& projection,
    avatar_emblem_mutation_db::ApplyRequest& request) {
    std::memset(&request, 0, sizeof(request));
    request.header = pending.request_header;
    const Inven_Item* const expected_items = pending.expected.GetInvenStart(1);
    const Inven_Item* const desired_items = pending.desired.GetInvenStart(1);
    if (!expected_items || !desired_items) return false;
    std::memcpy(request.expected_inventory, expected_items,
                sizeof(request.expected_inventory));
    std::memcpy(request.desired_inventory, desired_items,
                sizeof(request.desired_inventory));
    request.expected_emblem = projection.expected_emblem;
    request.desired_emblem = projection.desired_emblem;
    std::memcpy(request.expected_ipg_agency_no,
                projection.expected_ipg_agency_no,
                sizeof(request.expected_ipg_agency_no));
    std::memcpy(request.desired_ipg_agency_no,
                projection.desired_ipg_agency_no,
                sizeof(request.desired_ipg_agency_no));
    request.expected_avatar_slot = projection.expected_avatar_slot;
    request.desired_avatar_slot = projection.desired_avatar_slot;
    request.expected_avatar_stat = projection.expected_avatar_stat;
    request.desired_avatar_stat = projection.desired_avatar_stat;
    const int expected_expansion =
        pending.expected.get_avatar_inventory_expansion_slot_count();
    const int desired_expansion =
        pending.desired.get_avatar_inventory_expansion_slot_count();
    if (expected_expansion < 0 ||
        expected_expansion >
            oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount ||
        desired_expansion != expected_expansion) {
        return false;
    }
    request.expected_avatar_expansion_slot_count =
        static_cast<uint16_t>(expected_expansion);
    request.desired_avatar_expansion_slot_count =
        static_cast<uint16_t>(desired_expansion);
    return true;
}

}  // namespace

DatabaseProjection::DatabaseProjection()
    : avatar_mutation_kind(0u), avatar_ui_id(0u), expected_avatar_slot(0u),
      desired_avatar_slot(0u), expected_avatar_stat(0u),
      desired_avatar_stat(0u) {
    std::memset(&expected_emblem, 0, sizeof(expected_emblem));
    std::memset(&desired_emblem, 0, sizeof(desired_emblem));
    std::memset(expected_ipg_agency_no, 0,
                sizeof(expected_ipg_agency_no));
    std::memset(desired_ipg_agency_no, 0,
                sizeof(desired_ipg_agency_no));
}

bool QueuePreparedMutation(
    CUser* user,
    uint16_t command_id,
    uint8_t error_code,
    const CInventory& expected,
    const CInventory& desired,
    PacketBuf* prepared_response,
    const DatabaseProjection& projection,
    AcceptedCompletion accepted_completion,
    DestroyCompletionContext destroy_context,
    void* completion_context) {
    if (!user || !prepared_response || !accepted_completion ||
        !destroy_context || user->GetUID() < 0 || user->get_acc_id() <= 0 ||
        user->getCurCharacNo() <= 0 || user->GetServerGroup() < 0 ||
        user->GetServerGroup() >= 18 || projection.avatar_ui_id == 0u ||
        (command_id != 201u && command_id != 202u && command_id != 206u) ||
        g_pending_mutations.find(user->GetUID()) !=
            g_pending_mutations.end()) {
        return false;
    }

    PendingMutation* const pending = new (std::nothrow) PendingMutation;
    if (!pending || !pending->Initialize(expected, desired)) {
        delete pending;
        return false;
    }
    pending->prepared_response = prepared_response;
    pending->accepted_completion = accepted_completion;
    pending->destroy_context = destroy_context;
    pending->completion_context = completion_context;
    pending->owner_user_idx = user->GetUID();
    pending->account_id = static_cast<uint32_t>(user->get_acc_id());
    pending->charac_no = static_cast<uint32_t>(user->getCurCharacNo());
    pending->command_id = command_id;
    pending->error_code = error_code;
    pending->request_header.magic =
        avatar_emblem_mutation_db::kMessageMagic;
    pending->request_header.version =
        avatar_emblem_mutation_db::kMessageVersion;
    pending->request_header.operation =
        avatar_emblem_mutation_db::kOperationApply;
    pending->request_header.avatar_mutation_kind =
        projection.avatar_mutation_kind;
    pending->request_header.operation_token = AllocateOperationToken();
    pending->request_header.server_group = user->GetServerGroup();
    pending->request_header.owner_user_idx = user->GetUID();
    pending->request_header.account_id = pending->account_id;
    pending->request_header.charac_no = pending->charac_no;
    pending->request_header.avatar_ui_id = projection.avatar_ui_id;
    pending->request_header.command_id = command_id;

    avatar_emblem_mutation_db::ApplyRequest request;
    if (!FillApplyRequest(*pending, projection, request)) {
        delete pending;
        return false;
    }
    // DB_Q is FIFO, but a barrier alone only waits for saves that were
    // already queued. Normal gameplay can leave this live pre-image dirty
    // since the last save. Queue it before publishing the pending lock;
    // SaveInventory deliberately refuses snapshots once that lock exists.
    // A failed queue must not proceed to the durable avatar operation.
    if (user->SaveInventory() != 1) {
        LogManager::logFormat(1, __FILE__, "QueuePreparedMutation", __LINE__,
            "[AVATAR_TX][PRESAVE_REJECT] cmd=%u charac=%u",
            static_cast<unsigned int>(command_id), pending->charac_no);
        delete pending;
        return false;
    }
    try {
        const std::pair<PendingByUser::iterator, bool> inserted =
            g_pending_mutations.insert(
                std::make_pair(pending->owner_user_idx, pending));
        if (!inserted.second) {
            delete pending;
            return false;
        }
    } catch (...) {
        delete pending;
        return false;
    }
    if (!avatar_emblem_mutation_db::DBAvatarEmblemMutationOutbox::
            QueueApply(request)) {
        PendingByUser::iterator inserted =
            g_pending_mutations.find(pending->owner_user_idx);
        if (inserted != g_pending_mutations.end() &&
            inserted->second == pending) {
            g_pending_mutations.erase(inserted);
        }
        delete pending;
        return false;
    }
    pending->owns_inputs = true;
    return true;
}

bool HasPendingUser(int user_idx) {
    return g_pending_mutations.find(user_idx) != g_pending_mutations.end();
}

InterAvatarEmblemMutationOutbox::InterAvatarEmblemMutationOutbox()
    : TaiwanInterfaceInterDispatcher(
          static_cast<TaiwanInternalPack::T>(
              avatar_emblem_mutation_db::kTaiwanInnerCode)) {}

InterAvatarEmblemMutationOutbox::~InterAvatarEmblemMutationOutbox() {}

int InterAvatarEmblemMutationOutbox::dispatch_sig(CUser* user,
                                                   char* payload,
                                                   int payload_size) {
    (void)user;
    if (!payload || payload_size != static_cast<int>(
            sizeof(avatar_emblem_mutation_db::Result))) {
        return 0;
    }
    avatar_emblem_mutation_db::Result result;
    std::memcpy(&result, payload, sizeof(result));
    if (result.magic != avatar_emblem_mutation_db::kMessageMagic ||
        result.version != avatar_emblem_mutation_db::kMessageVersion ||
        result.operation != avatar_emblem_mutation_db::kOperationApply ||
        result.operation_token == 0ULL || result.owner_user_idx < 0 ||
        result.account_id == 0u || result.charac_no == 0u ||
        result.result > avatar_emblem_mutation_db::kResultRecoveryPending ||
        result.reserved != 0u ||
        (result.command_id != 201u && result.command_id != 202u &&
         result.command_id != 206u)) {
        return 0;
    }

    PendingByUser::iterator found =
        g_pending_mutations.find(result.owner_user_idx);
    if (found == g_pending_mutations.end()) {
        // Duplicate/late ACK: the operation token has no live owner.  The DB
        // row is already idempotent and login recovery owns any state-1 row.
        return 0;
    }
    PendingMutation* const pending = found->second;
    if (!pending ||
        result.operation_token != pending->request_header.operation_token ||
        result.account_id != pending->account_id ||
        result.charac_no != pending->charac_no ||
        result.command_id != pending->command_id) {
        return 0;
    }

    if (result.result != avatar_emblem_mutation_db::kResultSuccess) {
        // Keep the compare/rollback policy intact; log only the bounded
        // reason and owner so further client failures can be correlated.
        LogManager::logFormat(1, __FILE__, "AvatarMutationReply", __LINE__,
            "[AVATAR_TX][DB_REJECT] cmd=%u charac=%u result=%u",
            static_cast<unsigned int>(result.command_id), result.charac_no,
            static_cast<unsigned int>(result.result));
    }

    CGameManager* const manager = G_CGameManager();
    CUser* const online = manager
        ? manager->getUser(pending->owner_user_idx, 0) : 0;
    if (result.result ==
        avatar_emblem_mutation_db::kResultRecoveryPending) {
        // The DB has durable ownership but could not prove the complete
        // post-image in this session.  Publishing either success or a normal
        // retryable error would be unsafe.  Keep live state at the pre-image
        // and force the login recovery barrier to finish/reload the intent.
        if (SameOnlineIdentity(online, *pending)) {
            FailClosed(online);
        }
        EraseAndDestroy(found);
        return 0;
    }
    if (result.result == avatar_emblem_mutation_db::kResultStateConflict ||
        result.result == avatar_emblem_mutation_db::kResultInvalidRequest) {
        // A DB/live compare mismatch must not leave the stale online snapshot
        // available to a later generic save.  Reload the authoritative DB
        // image instead of turning this into a retryable command error.
        if (SameOnlineIdentity(online, *pending)) {
            FailClosed(online);
        }
        EraseAndDestroy(found);
        return 0;
    }
    if (result.result != avatar_emblem_mutation_db::kResultSuccess) {
        if (SameOnlineIdentity(online, *pending)) {
            (void)online->SendCmdErrorPacket(
                static_cast<ENUM_CMDPACKET>(pending->command_id),
                pending->error_code);
        }
        EraseAndDestroy(found);
        return 0;
    }
    if (!SameOnlineIdentity(online, *pending)) {
        // Durable state stays at applied/unacknowledged.  The next login
        // verifies/replays it before publishing inventory and then finalizes.
        EraseAndDestroy(found);
        return 0;
    }
    CInventory* const inventory = online->getCurCharacInvenW();
    if (!inventory) {
        FailClosed(online);
        EraseAndDestroy(found);
        return 0;
    }

    const avatar_emblem_transaction::PublishResult publish_result =
        avatar_emblem_transaction::PublishPreparedMutation(
            *inventory, pending->expected, pending->desired,
            SendPreparedResponse, pending);
    if (publish_result == avatar_emblem_transaction::kPublishAccepted) {
        pending->accepted_completion(online, pending->completion_context);
        // Queue failure leaves the row at state 1.  The already-durable
        // post-image remains authoritative and login recovery finalizes it.
        (void)avatar_emblem_mutation_db::DBAvatarEmblemMutationOutbox::
            QueueFinalize(pending->request_header);
    } else if (publish_result ==
               avatar_emblem_transaction::kPublishSendRejectedAndRolledBack) {
        // DB already owns the post-image, but the live graph is byte-for-byte
        // pre-image and no history/NOTI callback ran.  Disconnect forces the
        // next login through the durable recovery barrier.
        FailClosed(online);
    } else {
        // A concurrent CAS loss after the DB commit, or a failed rollback,
        // must never be followed by a legacy snapshot of the mixed image.
        FailClosed(online);
    }
    EraseAndDestroy(found);
    return 0;
}

}  // namespace avatar_emblem_mutation
