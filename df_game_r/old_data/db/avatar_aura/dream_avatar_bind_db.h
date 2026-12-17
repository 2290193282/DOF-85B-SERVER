#ifndef OLDSRV_OLD_DATA_DB_AVATAR_AURA_DREAM_AVATAR_BIND_DB_H_
#define OLDSRV_OLD_DATA_DB_AVATAR_AURA_DREAM_AVATAR_BIND_DB_H_

#include "common/config.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"

#include <stdint.h>

class Stream;

namespace dream_avatar_bind_db {

enum {
    kDbSignal = 805,
    kTaiwanInnerCode = 43,
    kMagic = 0x31424144u,  // DAB1
    kVersion = 1,
    kCommand = 926,
    kMaterialCount = 8,
    kInventoryBytes = oldsrv::config::kMainInventoryItemCount *
                      oldsrv::config::kInventoryItemRecordSize,
    kAgencyBytes = 24,
};

enum Operation {
    kApply = 1,
    kFinalize = 2,
};

enum ResultCode {
    kSuccess = 0,
    kInvalidRequest = 1,
    kStateConflict = 2,
    kDatabaseFailure = 3,
    // A durable intent/commit may exist. Never emit a retryable failure or
    // run another grant: keep this owner isolated until login recovery.
    kRecoveryPending = 4,
    kUnsupportedSchema = 5,
};

#pragma pack(push, 1)
struct Header {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t reserved;
    uint64_t operation_token;
    int32_t server_group;
    int32_t owner_user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t session_generation;
};

// All fields are derived from the authenticated server snapshot, never copied
// from the client packet alone. Slots use the persistent user_items slot space.
struct Material {
    uint32_t ui_id;
    uint32_t item_id;
    uint16_t slot;
    uint8_t stat;
    uint8_t item_lock_key;
    int32_t expire_date;
    char ipg_agency_no[kAgencyBytes];
};

struct CreatedAvatar {
    uint32_t item_id;
    uint16_t slot;
    uint16_t option;
    int32_t expire_date;
    char ipg_agency_no[kAgencyBytes];
    stAvatarEmblemInfo_t emblem;
    stAvatarExpansionInfo_t expansion;
    uint16_t hidden_option;
    uint16_t emblem_endurance;
};

struct ApplyRequest {
    Header header;
    uint8_t expected_inventory[kInventoryBytes];
    uint8_t desired_inventory[kInventoryBytes];
    uint16_t recipe_slot;
    uint16_t avatar_expansion_slot_count;
    uint32_t recipe_item_id;
    Material materials[kMaterialCount];
    CreatedAvatar created;
};

struct Result {
    Header header;
    uint8_t result;
    uint8_t reserved[3];
    uint32_t created_ui_id;
    int32_t created_reg_date;
};
#pragma pack(pop)

static_assert(sizeof(Header) == 36u, "dream DB header ABI");
static_assert(sizeof(Material) == 40u, "dream DB material ABI");
static_assert(sizeof(CreatedAvatar) == 74u, "dream DB created avatar ABI");
static_assert(sizeof(ApplyRequest) == 2u * kInventoryBytes + 438u, "dream DB request ABI");
static_assert(sizeof(Result) == 48u, "dream DB receipt ABI");

// Queueing is not a commit receipt. A caller must retain its detached graph,
// block competing saves/mutations and publish only a matching successful ACK.
// False means no request was enqueued; an exception is not that proof.
bool ValidateRequest(const ApplyRequest& request);


bool MakeAgencyNo(const Header& header, char output[kAgencyBytes]);


bool QueueApply(const ApplyRequest& request);


// A matching kFinalize result is emitted after the terminal journal commit.
// Retain the mutation/save fence until that successful final receipt.
bool QueueFinalize(const Header& applied_header);

// Called by the native inventory-login owner before publishing any old bag or
// avatar rows. False means an outstanding intent cannot yet be safely loaded.
bool RecoverPendingForCharacter(int server_group, uint32_t charac_no);

class Database : public DBDispatcher {
public:
    Database();
    virtual ~Database();
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
};

}  // namespace dream_avatar_bind_db

#endif
