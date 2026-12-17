#ifndef OLDSRV_OLD_DATA_DB_EVENT_RETURN_USER_REWARD_DB_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_EVENT_RETURN_USER_REWARD_DB_CONTRACT_H_

#include <stdint.h>

namespace return_user_reward_db {

enum {
    kTaiwanInnerCode = 35,
    kMessageMagic = 0x44525752u,  // "RWRD"
    kMessageVersion = 1,
    kMaximumServerGroupCount = 18,
    kCommandRequestReward = 640,
    kInternalCommandPrepareEligibility = 0xF001,
};

enum ResultCode {
    kResultSuccess = 0,
    kResultInvalidRequest = 1,
    kResultNotEligible = 2,
    kResultAlreadyReceived = 3,
    kResultIdentityMismatch = 4,
    kResultPolicyMismatch = 5,
    kResultConflictingReplay = 6,
    kResultRequestPending = 7,
    kResultDatabaseFailure = 255,
};

enum RewardState {
    kRewardStateNotTarget = 0,
    kRewardStateEligible = 1,
    kRewardStateReceived = 2,
};

#pragma pack(push, 4)

struct MessageHeader {
    uint32_t magic;
    uint16_t version;
    uint16_t command_id;
    uint64_t operation_token;
    int32_t server_group;
    int32_t owner_user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t login_time;
    uint32_t login_tick;
};

struct Request {
    MessageHeader header;
    uint32_t expected_return_expire_time;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint32_t reserved;
};

struct EligibilityRequest {
    MessageHeader header;
    uint32_t proposed_return_expire_time;
    uint32_t reserved;
};

struct Result {
    MessageHeader header;
    uint8_t result;
    uint8_t reward_state;
    uint8_t duplicate_replay;
    uint8_t already_delivered;
    uint64_t delivery_key;
    uint32_t return_expire_time;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint32_t reserved[2];
};

struct EligibilityResult {
    MessageHeader header;
    uint8_t result;
    uint8_t reward_state;
    uint16_t reserved;
    uint32_t return_expire_time;
};

#pragma pack(pop)

static_assert(sizeof(MessageHeader) == 40u,
              "return-user reward identity header ABI changed");
static_assert(sizeof(Request) == 56u,
              "return-user reward request ABI changed");
static_assert(sizeof(EligibilityRequest) == 48u,
              "return-user eligibility request ABI changed");
static_assert(sizeof(Result) == 72u,
              "return-user reward result ABI changed");
static_assert(sizeof(EligibilityResult) == 48u,
              "return-user eligibility result ABI changed");

bool IsValidRequest(const Request& request, int routed_user_idx);
bool IsValidResultEnvelope(const Result& result);
void InitializeResult(const Request& request, Result* result);
bool IsValidEligibilityRequest(const EligibilityRequest& request,
                               int routed_user_idx);
bool IsValidEligibilityResult(const EligibilityResult& result);
void InitializeEligibilityResult(const EligibilityRequest& request,
                                 EligibilityResult* result);

}  // namespace return_user_reward_db

#endif  // OLDSRV_OLD_DATA_DB_EVENT_RETURN_USER_REWARD_DB_CONTRACT_H_
