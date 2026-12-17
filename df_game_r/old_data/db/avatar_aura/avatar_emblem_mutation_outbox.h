#ifndef OLDSRV_OLD_DATA_DB_AVATAR_AURA_AVATAR_EMBLEM_MUTATION_OUTBOX_H_
#define OLDSRV_OLD_DATA_DB_AVATAR_AURA_AVATAR_EMBLEM_MUTATION_OUTBOX_H_

#include "common/config.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"

#include <stdint.h>

class Stream;

namespace avatar_emblem_mutation_db {

enum {
    kTaiwanInnerCode = 33,
    kMessageMagic = 0x4d454156u,  // "VAEM"
    kMessageVersion = 1,
    kInventoryBytes =
        oldsrv::config::kMainInventoryItemCount *
        oldsrv::config::kInventoryItemRecordSize,
    kIpgAgencyBytes = 0x18,
    // Legacy DB_Q FIFO owner.  The apply request enters and executes in this
    // queue, so every earlier SIG_SAVE_INVENTORY has completed before this
    // same worker creates the durable intent and applies its post-image.
    // Slot 821 is a verified hole in the restored 0..851 table.  Keep the
    // DNF12 expansion owner at 852 without growing DBTask past its fixed
    // i386 0xD58 ABI (queue index + 853 dispatcher pointers).
    kLegacyBarrierSignal = 821,
};

enum Operation {
    kOperationApply = 1,
    kOperationFinalize = 2,
};

enum AvatarMutationKind {
    kAvatarMutationJewelSocket = 1,
    kAvatarMutationDisjointHistory = 2,
};

enum ResultCode {
    kResultSuccess = 0,
    kResultInvalidRequest = 1,
    kResultStateConflict = 2,
    kResultDatabaseFailure = 3,
    // A state-0 durable intent exists, but one of its post-image writes could
    // not be completed.  The runtime must not emit success or a normal error;
    // it disconnects and login recovery idempotently finishes the intent.
    kResultRecoveryPending = 4,
};

struct RequestHeader {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t avatar_mutation_kind;
    uint64_t operation_token;
    int32_t server_group;
    int32_t owner_user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t avatar_ui_id;
    uint16_t command_id;
    uint16_t reserved;
};

struct ApplyRequest {
    RequestHeader header;
    uint8_t expected_inventory[kInventoryBytes];
    uint8_t desired_inventory[kInventoryBytes];
    stAvatarEmblemInfo_t expected_emblem;
    stAvatarEmblemInfo_t desired_emblem;
    char expected_ipg_agency_no[kIpgAgencyBytes];
    char desired_ipg_agency_no[kIpgAgencyBytes];
    uint16_t expected_avatar_slot;
    uint16_t desired_avatar_slot;
    uint8_t expected_avatar_stat;
    uint8_t desired_avatar_stat;
    uint16_t expected_avatar_expansion_slot_count;
    uint16_t desired_avatar_expansion_slot_count;
    uint8_t reserved_tail[2];
};

struct FinalizeRequest {
    RequestHeader header;
};

struct Result {
    uint32_t magic;
    uint16_t version;
    uint8_t result;
    uint8_t operation;
    uint64_t operation_token;
    int32_t owner_user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    uint16_t command_id;
    uint16_t reserved;
};

class DBAvatarEmblemMutationBarrier : public DBDispatcher {
public:
    DBAvatarEmblemMutationBarrier();
    virtual ~DBAvatarEmblemMutationBarrier();
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
};

class DBAvatarEmblemMutationOutbox : public TaiwanInterfaceDBDispatcher {
public:
    DBAvatarEmblemMutationOutbox();
    virtual ~DBAvatarEmblemMutationOutbox();
    virtual int dispatch(int signal, int user_idx, Stream* stream);

    static bool QueueApply(const ApplyRequest& request);
    static bool QueueFinalize(const RequestHeader& applied_header);
};

// Runs before signal-8 inventory projection.  Every unacknowledged durable
// post-image is verified or idempotently replayed before login can publish an
// older inventory/avatar snapshot.
bool RecoverPendingForCharacter(int server_group, uint32_t charac_no);

}  // namespace avatar_emblem_mutation_db

#endif  // OLDSRV_OLD_DATA_DB_AVATAR_AURA_AVATAR_EMBLEM_MUTATION_OUTBOX_H_
