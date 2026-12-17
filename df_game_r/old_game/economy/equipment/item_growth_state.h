#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_ITEM_GROWTH_STATE_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_ITEM_GROWTH_STATE_H_

#include "infra/concurrent/thread/mutex.h"

#include <stdint.h>
#include <map>


struct itemGloballyUniqueIdentifier_t;

namespace item_growth_state {

enum { kGuidBytes = 10 };

// Packet-visible state stored outside the fixed 0627 Inven_Item ABI.  The
// ten-byte item GUID is the sole identity: slot, owner and item id can all
// change while a growth item moves through inventory, cargo or mail.
struct State {
    State();
    State(uint16_t progress_value, uint8_t fatigue_value);

    uint16_t progress;
    uint8_t fatigue_state;
};

// A stage change crosses the native SQL006 growth row, the legacy inventory
// snapshot and the client notification.  The process-owned transaction lives
// beside the per-GUID growth cache so the DB ACK can atomically claim exactly
// one in-flight transition without depending on a CUser slot address.
enum StageTransitionPhase {
    kStageTransitionNone = 0,
    kStageTransitionWaitingReset = 1,
    kStageTransitionWaitingCompensation = 2,
    kStageTransitionBlocked = 3,
    kStageTransitionWaitingPersistedProof = 4,
    kStageTransitionApplyingReset = 5,
};

enum StagePersistenceOperation {
    kStagePersistenceOperationUnknown = 0,
    kStagePersistenceOperationReset,
    kStagePersistenceOperationCompensate,
    kStagePersistenceOperationFinalize,
};

enum StagePersistenceClaim {
    kStagePersistenceClaimUnknown = 0,
    kStagePersistenceClaimStaleIdentity,
    kStagePersistenceClaimMessageMismatch,
    kStagePersistenceClaimResetFailed,
    kStagePersistenceClaimFailedRetained,
    kStagePersistenceClaimApplyReset,
    kStagePersistenceClaimCompensated,
    kStagePersistenceClaimFinalized,
    kStagePersistenceClaimOutOfOrder,
};

struct StageTransition {
    StageTransition();

    uint32_t correlation;
    int32_t user_idx;
    int32_t account_id;
    int32_t charac_no;
    int32_t server_group;
    uint8_t phase;
    uint8_t action;
    uint8_t item_space;
    uint16_t slot;
    uint32_t source_item_id;
    uint32_t output_item_id;
    uint8_t guid[kGuidBytes];
    State previous_state;
    uint8_t error;
    bool error_sent;
};

// Neutral projection of the signal-140 SQL006 result.  The database module
// translates its write modes into this operation vocabulary; the growth
// owner remains independent of DB packet declarations and can claim the ACK
// under the same lock that protects the pending transition.
struct StagePersistenceAck {
    StagePersistenceAck();

    int32_t current_user_idx;
    int32_t current_account_id;
    int32_t current_charac_no;
    int32_t current_server_group;
    uint32_t correlation;
    int32_t owner_user_idx;
    int32_t message_server_group;
    uint8_t guid[kGuidBytes];
    uint8_t operation;
    bool succeeded;
};

// Process cache for the database-owned per-instance equipment-growth state.
// The ten-byte item GUID is the official cross-container identity; inventory,
// account cargo and mailbox preloads publish rows here before their ordinary
// response is released to the game thread.  This is a real GlobalData-owned
// manager, not a function-static sidecar, and therefore has explicit startup
// and shutdown ordering with the DB/dispatch runtime.
class CItemGrowthStateManager {
public:
    CItemGrowthStateManager();
    ~CItemGrowthStateManager();

    bool Find(const itemGloballyUniqueIdentifier_t& guid,
              State* state);
    bool FindBytes(const void* guid_bytes, State* state);
    bool Install(const itemGloballyUniqueIdentifier_t& guid,
                 const State& state);
    bool InstallBytes(const void* guid_bytes, const State& state);
    // A newly generated growth item must publish its zero state exactly once.
    // A duplicate GUID is rejected instead of overwriting durable state.
    bool InstallInitial(const itemGloballyUniqueIdentifier_t& guid);
    bool Update(const itemGloballyUniqueIdentifier_t& guid,
                const State& state);
    bool UpdateBytes(const void* guid_bytes, const State& state);
    bool HasStageTransition(int32_t user_idx);
    bool BeginStageTransition(const StageTransition& transition);
    bool PrepareStageCompensation(int32_t user_idx,
                                  uint8_t error,
                                  StageTransition* transition);
    StagePersistenceClaim ClaimStagePersistenceAck(
        const StagePersistenceAck& ack,
        uint8_t failure_error,
        StageTransition* transition);
    void EraseStageTransition(int32_t user_idx, uint32_t correlation);
    bool SetStageTransitionPhase(int32_t user_idx,
                                 uint32_t correlation,
                                 uint8_t phase,
                                 uint8_t error,
                                 bool error_sent);
    void Clear();

private:
    struct ItemGuid {
        uint8_t bytes[kGuidBytes];

        bool operator<(const ItemGuid& other) const;
    };

    typedef std::map<ItemGuid, State> StateMap;
    typedef std::map<int32_t, StageTransition> StageTransitionMap;
    static bool MakeKey(const void* guid_bytes, ItemGuid* key);
    Mutex mutex_;
    StateMap states_;
    StageTransitionMap stage_transitions_;
};

bool IsValidGuid(const void* guid_bytes);
bool Lookup(const itemGloballyUniqueIdentifier_t& guid, State* state);
bool LookupBytes(const void* guid_bytes, State* state);
// Item serializers call this boundary instead of guessing that a missing
// growth row means zero.  Non-growth/empty items legitimately project zero;
// a known growth prototype requires a valid GUID and a preloaded manager row.
bool ResolveForSerialization(
    int item_id,
    const itemGloballyUniqueIdentifier_t& guid,
    State* state);
bool ResolveForSerializationBytes(int item_id,
                                  const void* guid_bytes,
                                  State* state);
bool Install(const itemGloballyUniqueIdentifier_t& guid, const State& state);
bool InstallBytes(const void* guid_bytes, const State& state);
bool InstallInitial(const itemGloballyUniqueIdentifier_t& guid);
bool Update(const itemGloballyUniqueIdentifier_t& guid, const State& state);
bool UpdateBytes(const void* guid_bytes, const State& state);
bool HasStageTransition(int32_t user_idx);
bool BeginStageTransition(const StageTransition& transition);
bool PrepareStageCompensation(int32_t user_idx,
                              uint8_t error,
                              StageTransition* transition);
StagePersistenceClaim ClaimStagePersistenceAck(
    const StagePersistenceAck& ack,
    uint8_t failure_error,
    StageTransition* transition);
void EraseStageTransition(int32_t user_idx, uint32_t correlation);
bool SetStageTransitionPhase(int32_t user_idx,
                             uint32_t correlation,
                             uint8_t phase,
                             uint8_t error,
                             bool error_sent);

}  // namespace item_growth_state

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_ITEM_GROWTH_STATE_H_
