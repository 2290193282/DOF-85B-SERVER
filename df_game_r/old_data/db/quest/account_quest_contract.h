#ifndef OLDSRV_OLD_DATA_DB_QUEST_ACCOUNT_QUEST_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_QUEST_ACCOUNT_QUEST_CONTRACT_H_

#include <stdint.h>

namespace account_quest_db {

enum {
    kTaiwanEnvelopeSignal = 846,
    kTaiwanInnerCode = 37,
    kMessageMagic = 0x54535141u,  // "AQST"
    kMessageVersion = 1,
    kInternalCommandLoad = 0xF101,
    kInternalCommandAcknowledge = 0xF102,
    kMaximumStateRecords = 512,
    kMaximumCollisionQuests = 32,
};

enum Operation {
    kOperationLoad = 1,
    kOperationAccept = 2,
    kOperationTrigger = 3,
    kOperationGiveup = 4,
    kOperationFinish = 5,
    kOperationAcknowledge = 6,
};

enum PersistedState {
    kStateAbsent = 0,
    kStateActive = 1,
    kStateCleared = 2,
};

enum ResultCode {
    kResultSuccess = 0,
    kResultInvalidRequest = 1,
    kResultIdentityMismatch = 2,
    kResultOwnerRevisionConflict = 3,
    kResultStateRevisionConflict = 4,
    kResultCollisionQuestCleared = 5,
    kResultConflictingReplay = 6,
    kResultCapacityExceeded = 7,
    kResultFeatureDisabled = 8,
    kResultDatabaseFailure = 255,
};

#pragma pack(push, 1)

// Pointer-free identity shared by FEATURE_DB_Q and DISPATCH_Q.  The UID is a
// routing hint only; every result is rechecked against the session increment,
// account, character and server group before live state is published.
struct MessageHeader {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t reserved_07;
    uint64_t operation_token;
    int32_t server_group;
    int32_t owner_user_idx;
    uint32_t session_increment_id;
    uint32_t account_id;
    uint32_t charac_no;
    uint16_t command_id;
    uint16_t reserved_26;
};

struct LoadRequest {
    MessageHeader header;
};

struct StateRecord {
    uint32_t quest_index;
    uint8_t state;
    uint8_t reserved_05[3];
    uint32_t trigger_value;
    uint64_t revision;
};

struct LoadResult {
    MessageHeader header;
    uint8_t result;
    uint8_t reserved_29[3];
    uint64_t owner_revision;
    uint16_t record_count;
    uint16_t reserved_36;
    StateRecord records[kMaximumStateRecords];
};

// This contract is complete even while the gameplay producer remains gated.
// The reward fingerprint binds a future finish operation to the immutable
// reward plan held by its operation outbox; a zero fingerprint is never a
// valid finish request.
struct MutationRequest {
    MessageHeader header;
    uint32_t quest_index;
    uint64_t expected_owner_revision;
    uint64_t expected_state_revision;
    uint8_t expected_state;
    uint8_t desired_state;
    uint16_t collision_count;
    uint32_t expected_trigger_value;
    uint32_t desired_trigger_value;
    uint32_t collision_quest_indices[kMaximumCollisionQuests];
    uint8_t reward_fingerprint[32];
};

struct MutationResult {
    MessageHeader header;
    uint8_t result;
    uint8_t state;
    uint8_t duplicate_replay;
    uint8_t reserved_2b;
    uint64_t owner_revision;
    uint64_t state_revision;
    uint32_t trigger_value;
    uint32_t quest_index;
};

// The game thread sends this only after the exact MutationResult has been
// revalidated and projected into the selected character.  It changes no
// quest state; it only retires the durable result from the recovery set.
struct AcknowledgeRequest {
    MessageHeader header;
    uint8_t applied_operation;
    uint8_t reserved_29[3];
    uint32_t quest_index;
    uint64_t projected_owner_revision;
};

#pragma pack(pop)

static_assert(sizeof(MessageHeader) == 40u,
              "account-quest identity wire size changed");
static_assert(sizeof(LoadRequest) == 40u,
              "account-quest load request wire size changed");
static_assert(sizeof(StateRecord) == 20u,
              "account-quest state record wire size changed");
static_assert(sizeof(LoadResult) == 10296u,
              "account-quest load result wire size changed");
static_assert(sizeof(MutationRequest) == 232u,
              "account-quest mutation request wire size changed");
static_assert(sizeof(MutationResult) == 68u,
              "account-quest mutation result wire size changed");
static_assert(sizeof(AcknowledgeRequest) == 56u,
              "account-quest acknowledge wire size changed");

bool IsValidHeader(const MessageHeader& header, uint8_t operation);
bool IsValidLoadRequest(const LoadRequest& request, int routed_user_idx);
bool IsValidLoadResult(const LoadResult& result);
bool IsValidMutationRequest(const MutationRequest& request,
                            int routed_user_idx);
bool IsValidMutationResult(const MutationResult& result);
bool IsValidAcknowledgeRequest(const AcknowledgeRequest& request,
                               int routed_user_idx);

}  // namespace account_quest_db

#endif  // OLDSRV_OLD_DATA_DB_QUEST_ACCOUNT_QUEST_CONTRACT_H_
