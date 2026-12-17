#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_MANAGER_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_MANAGER_H_

#include <stddef.h>
#include <stdint.h>

#include <map>
#include <set>
#include <string>
#include <vector>

#include "infra/concurrent/thread/mutex.h"
#include "old_game/dungeon/raid/raid_create_request.h"
#include "old_game/dungeon/raid/raid_manager_work_request.h"
#include "old_game/dungeon/raid/raid_rejoin_request.h"
#include "old_game/dungeon/raid/raid_set_waiting_request.h"

namespace raid {

typedef void (*RaidStartCancellationCallback)(int32_t raid_id);
typedef void (*RaidDestroyedCallback)(int32_t raid_id);

// Stable runtime identity.  The transient socket UID and CUser address are
// intentionally excluded so reconnect/session reuse cannot inherit a raid.
struct RaidUserIdentity {
    RaidUserIdentity();
    RaidUserIdentity(int32_t account_id_value, int32_t character_id_value);

    bool IsValid() const;
    bool operator<(const RaidUserIdentity& other) const;
    bool operator==(const RaidUserIdentity& other) const;

    int32_t account_id;
    int32_t character_id;
};

// These are server-owned lifecycle names, not aliases for the target
// client's internal numeric state values.  The target evidence proves that
// START_RAID is emitted from two pre-start states; created and waiting model
// only that proven boundary.
enum RaidLifecycleState {
    RAID_LIFECYCLE_CREATED = 0,
    RAID_LIFECYCLE_WAITING = 1,
    RAID_LIFECYCLE_STARTED = 2,
};

// Command error branches observed by the target response handlers.  Only the
// wire shape is claimed here; broader localized/business meaning remains
// owned by the future complete Raid service.
enum RaidCommandErrorCode {
    RAID_COMMAND_ERROR_REQUIREMENT_LIST = 17,
    RAID_COMMAND_ERROR_REJECTED = 19,
};

// Immutable startup policy projected from one authoritative RaidDefinition.
// It deliberately contains only fields owned by the creation/start/reconnect
// state machine; dungeon operations and reward tables remain with their own
// services.
struct RaidDefinitionPolicy {
    RaidDefinitionPolicy();

    bool IsValid() const;

    int32_t raid_config_index;
    int32_t member_max;
    int32_t start_minimum_member;
    int32_t disconnect_wait_seconds;
    int32_t start_delay_seconds;
    uint32_t entry_cost_item_id;
    uint32_t entry_cost_item_count;
};

// Stable Raid-owned member projection.  CUser/CParty pointers are never
// retained; the ordinary four-member party remains a separate physical ABI.
struct RaidMember {
    RaidMember();

    bool IsValid() const;

    RaidUserIdentity identity;
    uint16_t user_id;
    std::string character_name_cp936;
    uint32_t job;
    uint8_t grow_type;
    uint16_t party_group;
};

struct RaidCommandResult {
    RaidCommandResult();

    void SetSuccess(int32_t created_raid_id);
    void SetFailure(uint8_t error_code);
    void SetRequirementFailure(const std::vector<int32_t>& detail_ids);

    bool success;
    uint8_t error;
    int32_t raid_id;
    std::vector<int32_t> failure_detail_ids;
};

struct RaidRuntimeSnapshot {
    RaidRuntimeSnapshot();

    int32_t raid_id;
    int32_t raid_config_index;
    std::string raid_name_cp936;
    RaidUserIdentity leader;
    RaidLifecycleState state;
    uint32_t revision;
    bool start_authorized;
    std::vector<int32_t> start_failure_detail_ids;
    RaidDefinitionPolicy policy;
    RaidMember leader_member;
    std::vector<RaidMember> members;
    size_t disconnected_member_count;
};

// Opaque two-phase mutation token.  Dispatchers build and finalize the target
// response before Commit(), so allocation/serialization failure leaves the
// runtime unchanged.  Commit rechecks the revision under the manager mutex.
class RaidTransition {
public:
    RaidTransition();

private:
    friend class RaidManager;

    enum Kind {
        TRANSITION_NONE = 0,
        TRANSITION_CREATE,
        TRANSITION_LEAVE,
        TRANSITION_START,
        TRANSITION_SET_WAITING,
        TRANSITION_REJOIN,
        TRANSITION_ASSIGN_PARTY_GROUP,
        TRANSITION_REMOVE_MEMBER,
        TRANSITION_SYNC_PARTY,
    };

    Kind kind_;
    RaidUserIdentity actor_;
    int32_t raid_id_;
    int32_t raid_config_index_;
    std::string raid_name_cp936_;
    std::vector<RaidMember> members_;
    uint32_t expected_revision_;
    RaidLifecycleState expected_state_;
    RaidLifecycleState next_state_;
    int32_t rejoin_candidate_value_;
    bool leave_disbands_;
    RaidUserIdentity target_member_;
    uint16_t target_user_id_;
    uint16_t target_party_group_;
};

class RaidManager {
public:
    RaidManager();

    bool PrepareCreate(const RaidUserIdentity& actor,
                       const RaidCreateRequest& request,
                       const std::vector<RaidMember>& initial_party,
                       RaidTransition* transition,
                       RaidCommandResult* result);
    bool PrepareLeave(const RaidUserIdentity& actor,
                      RaidTransition* transition,
                      RaidCommandResult* result);
    bool PrepareStart(const RaidUserIdentity& actor,
                      RaidTransition* transition,
                      RaidCommandResult* result);
    bool PrepareSetWaiting(const RaidUserIdentity& actor,
                           const RaidSetWaitingRequest& request,
                           RaidTransition* transition,
                           RaidCommandResult* result);
    bool PrepareRejoin(const RaidUserIdentity& actor,
                       const RaidRejoinRequest& request,
                       RaidTransition* transition,
                       RaidCommandResult* result);

    // CMD670 has two target-proven operations: leader-only member formation
    // assignment and leader-only member removal.  Both are revision-bound and
    // valid only before the Raid starts.
    bool PrepareManagerWork(const RaidUserIdentity& actor,
                            const RaidManagerWorkRequest& request,
                            RaidTransition* transition,
                            RaidCommandResult* result);

    // Server-owned ordinary-party projection, not a new client command.
    // The complete roster must retain every identity/UID/display field;
    // only formation numbers and display order may change. The caller owns
    // ordinary party authorization and commits only after its physical edit.
    bool PreparePartyFormationSync(
        const RaidUserIdentity& actor,
        const std::vector<RaidMember>& ordered_members,
        RaidTransition* transition,
        RaidCommandResult* result);
    bool ProjectPreparedPartyFormation(
        const RaidTransition& transition,
        RaidRuntimeSnapshot* snapshot) const;

    bool Commit(const RaidTransition& transition);

    // Incremental registration is retained only as a pre-startup test/bring-up
    // seam.  The first complete ReplaceRaidDefinitions publication seals it;
    // production callers cannot add a config index that is absent from the
    // immutable authoritative catalog.
    bool RegisterRaidDefinition(int32_t raid_config_index);
    // Replaces the complete startup definition set in one publication.  The
    // operation fails while any Raid/session index is live, so a malformed or
    // partial reload cannot invalidate an active Raid.
    bool ReplaceRaidDefinitions(
        const std::vector<RaidDefinitionPolicy>& policies);
    bool ConfigureStartBarrier(
        const RaidUserIdentity& actor,
        bool authorized,
        const std::vector<int32_t>& failure_detail_ids);
    // Installs the runtime reservation-release callback once.  Keeping the
    // callback as a function pointer preserves RaidManager's independent test
    // and ABI boundary while allowing every successful topology mutation to
    // cancel a pending delayed start immediately.
    bool InstallStartCancellationCallback(
        RaidStartCancellationCallback callback);
    // Installs the independent Raid-instance cleanup owner.  The callback is
    // invoked exactly when EraseRaidLocked removes the manager record; it must
    // not call back into RaidManager.
    bool InstallRaidDestroyedCallback(RaidDestroyedCallback callback);
    // The target NOTI589 reader sends the complete Raid object's first dword
    // back through CMD669, so the candidate value is the Raid id and is not a
    // caller-selected token.
    bool DetachForRejoin(const RaidUserIdentity& actor);
    size_t ExpireRejoinCandidates(uint64_t now_epoch_seconds);
    // Uses the server wall clock.  Dispatch/session entry points call this
    // opportunistically; a future periodic timer may call the explicit-time
    // overload for deterministic scheduling.
    size_t ExpireRejoinCandidatesNow();

    // Future invitation/party-admission owners attach one ordinary CParty at
    // a time.  This is a manager API, not an invented interpretation of
    // CMD670.  It stages all indexes and publishes atomically.
    bool AttachParty(const RaidUserIdentity& raid_leader,
                     const std::vector<RaidMember>& party_members);

    bool GetRejoinCandidate(const RaidUserIdentity& actor,
                            RaidRuntimeSnapshot* snapshot,
                            int32_t* candidate_value) const;

    bool GetSnapshot(const RaidUserIdentity& actor,
                     RaidRuntimeSnapshot* snapshot) const;
    // Allocation-free active membership lookup for town admission/visibility.
    // Detached reconnect candidates are not active until REJOIN commits.
    int32_t GetActiveRaidId(const RaidUserIdentity& actor) const;
    size_t GetRaidCount() const;
    // Channel-wide find-team list support: copies every live Raid in id
    // order.  Returns 0 on allocation failure as well as on an empty channel;
    // callers that must distinguish can check the vector.
    size_t GetAllSnapshots(std::vector<RaidRuntimeSnapshot>* snapshots) const;

private:
    struct RaidRecord {
        RaidRecord();

        int32_t raid_id;
        int32_t raid_config_index;
        std::string raid_name_cp936;
        RaidUserIdentity leader;
        RaidLifecycleState state;
        uint32_t revision;
        bool start_authorized;
        std::vector<int32_t> start_failure_detail_ids;
        RaidDefinitionPolicy policy;
        std::map<RaidUserIdentity, RaidMember> members;
    };

    struct RejoinCandidate {
        RejoinCandidate();

        int32_t raid_id;
        RaidUserIdentity user;
        int32_t candidate_value;
        uint64_t expires_at_epoch_seconds;
    };

    typedef std::map<int32_t, RaidRecord> RaidMap;
    typedef std::map<RaidUserIdentity, int32_t> UserRaidMap;
    typedef std::map<RaidUserIdentity, RejoinCandidate>
        RejoinCandidateMap;
    typedef std::map<int32_t, RaidDefinitionPolicy>
        RaidDefinitionPolicyMap;

    int32_t FindAvailableRaidIdLocked() const;
    bool FindActorRaidLocked(const RaidUserIdentity& actor,
                             RaidMap::iterator* raid);
    bool FindActorRaidLocked(const RaidUserIdentity& actor,
                             RaidMap::const_iterator* raid) const;
    bool CopySnapshot(const RaidRecord& record,
                      size_t disconnected_member_count,
                      RaidRuntimeSnapshot* snapshot) const;
    size_t CountDisconnectedMembersLocked(int32_t raid_id) const;
    bool StartTopologyReadyLocked(const RaidRecord& record) const;
    void EraseRaidLocked(RaidMap::iterator raid);

    mutable Mutex mutex_;
    RaidDefinitionPolicyMap raid_definition_policies_;
    bool raid_definitions_replaced_;
    RaidMap raids_;
    UserRaidMap user_raids_;
    RejoinCandidateMap rejoin_candidates_;
    int32_t next_raid_id_;
    RaidStartCancellationCallback start_cancellation_callback_;
    RaidDestroyedCallback raid_destroyed_callback_;

    RaidManager(const RaidManager&);
    RaidManager& operator=(const RaidManager&);
};

RaidManager& GetRaidManager();

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_MANAGER_H_
