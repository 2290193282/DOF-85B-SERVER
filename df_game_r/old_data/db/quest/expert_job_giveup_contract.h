#ifndef OLDSRV_OLD_DATA_DB_QUEST_EXPERT_JOB_GIVEUP_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_QUEST_EXPERT_JOB_GIVEUP_CONTRACT_H_

#include "old_data/db/quest/expert_job_payload.h"

#include <stdint.h>

namespace expert_job_giveup_db {

enum {
    // DBTask remains queue index + 853 pointers (slots 0..852).  Signal 820
    // is a proven empty slot; avatar-emblem recovery owns 821 and avatar
    // inventory expansion owns 852.
    kLegacyBarrierSignal = 820,
    kTaiwanEnvelopeSignal = 846,
    // Taiwan feature DB and Inter maps use the first free code after 35.
    kTaiwanInnerCode = 36,
    kMessageMagic = 0x50474a45u,  // "EJGP"
    kFailStopMarker = 0x504f5453u,  // "STOP"
    kMessageVersion = 1,
    kMaximumQuestMutations = 256,
    kMaximumSkillMutations = 408,
    kMaximumPersistedGiveupCount = 255,
    kQuestClearBytes = 0x7530,
    kSkillCommandBytes = 200,
};

enum Operation {
    kOperationApply = 1,
    kOperationSelectCharacterPreflight = 2,
    kOperationFinalize = 3,
};

enum ResultCode {
    kResultSuccess = 0,
    kResultInvalidRequest = 1,
    kResultStateConflict = 2,
    kResultDatabaseFailure = 3,
    // A durable intent exists and must be replayed before the character can
    // be selected again.  No client success is permitted for this result.
    kResultRecoveryPending = 4,
};

#pragma pack(push, 1)

struct RequestHeader {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t reserved_07;
    uint64_t operation_token;
    int32_t server_group;
    int32_t owner_user_idx;
    uint32_t session_unique_id;
    uint32_t account_id;
    uint32_t charac_no;
    uint16_t command_id;
    uint16_t reserved_26;
};

struct SkillMutation {
    uint16_t tree_index;
    uint16_t slot_index;
    uint8_t expected_skill_index;
    int8_t expected_skill_level;
    uint8_t desired_skill_index;
    int8_t desired_skill_level;
};

struct PersistedSkillProjection {
    uint32_t remain_sp_first;
    uint32_t remain_sp_second;
    uint32_t remain_sfp_first;
    uint32_t remain_sfp_second;
    uint8_t first_tree[408];
    uint8_t second_tree[408];
    uint8_t skill_commands[kSkillCommandBytes];
    uint8_t script_version;
};

// The request contains deterministic mutations and pre/post hashes.  The DB
// worker rebuilds both projections from authoritative rows and accepts them
// only through exact expected-or-desired CAS plus post-write readback.
struct ApplyRequest {
    RequestHeader header;
    uint32_t expected_money;
    uint32_t desired_money;
    int32_t expected_expert_job_type;
    int32_t desired_expert_job_type;
    int32_t expected_expert_job_exp;
    int32_t desired_expert_job_exp;
    uint32_t expected_remain_sp_first;
    uint32_t desired_remain_sp_first;
    uint32_t expected_remain_sp_second;
    uint32_t desired_remain_sp_second;
    uint32_t expected_remain_sfp_first;
    uint32_t desired_remain_sfp_first;
    uint32_t expected_remain_sfp_second;
    uint32_t desired_remain_sfp_second;
    SIG_EXPERT_JOB expected_expert_job;
    SIG_EXPERT_JOB desired_expert_job;
    uint8_t expected_quest_sha256[32];
    uint8_t desired_quest_sha256[32];
    uint8_t expected_skill_sha256[32];
    uint8_t desired_skill_sha256[32];
    uint16_t quest_mutation_count;
    uint16_t skill_mutation_count;
    uint16_t quest_indexes[kMaximumQuestMutations];
    SkillMutation skill_mutations[kMaximumSkillMutations];
};

struct PreflightRequest {
    RequestHeader header;
};

struct FinalizeRequest {
    RequestHeader header;
};

// Appended only to the reserved Inter signal-1 disconnect continuation.
// Legacy signal-1 messages have a zero-byte payload; the marker and full
// identity prevent a delayed continuation from disconnecting a reused UID.
struct FailStopRequest {
    uint32_t marker;
    RequestHeader header;
};

struct Result {
    uint32_t magic;
    uint16_t version;
    uint8_t result;
    uint8_t operation;
    uint64_t operation_token;
    int32_t owner_user_idx;
    uint32_t session_unique_id;
    uint32_t account_id;
    uint32_t charac_no;
    uint16_t command_id;
    uint16_t reserved_26;
};

#pragma pack(pop)

static_assert(sizeof(RequestHeader) == 40u,
              "expert-job give-up request header wire size changed");
static_assert(sizeof(ApplyRequest) == 4100u,
              "expert-job give-up durable request_blob contract changed");
static_assert(sizeof(PreflightRequest) == 40u,
              "expert-job give-up preflight wire size changed");
static_assert(sizeof(FinalizeRequest) == 40u,
              "expert-job give-up finalize wire size changed");
static_assert(sizeof(FailStopRequest) == 44u,
              "expert-job give-up fail-stop wire size changed");
static_assert(sizeof(Result) == 36u,
              "expert-job give-up ACK wire size changed");

}  // namespace expert_job_giveup_db

#endif  // OLDSRV_OLD_DATA_DB_QUEST_EXPERT_JOB_GIVEUP_CONTRACT_H_
