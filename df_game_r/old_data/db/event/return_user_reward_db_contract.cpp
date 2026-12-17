#include "old_data/db/event/return_user_reward_db_contract.h"

#include <string.h>

#include "common/config.h"

namespace return_user_reward_db {
namespace {

bool IsKnownResult(uint8_t result) {
    return result <= kResultRequestPending ||
           result == kResultDatabaseFailure;
}

bool IsKnownState(uint8_t state) {
    return state <= kRewardStateReceived;
}

bool HasValidRoutedIdentity(const MessageHeader& header,
                            int routed_user_idx) {
    return header.magic == kMessageMagic &&
           header.version == kMessageVersion &&
           header.operation_token != 0u && header.server_group >= 0 &&
           header.server_group < kMaximumServerGroupCount &&
           header.owner_user_idx >= 0 &&
           header.owner_user_idx == routed_user_idx &&
           header.account_id != 0u && header.login_time != 0u;
}

}  // namespace

bool IsValidRequest(const Request& request, int routed_user_idx) {
    const MessageHeader& header = request.header;
    return HasValidRoutedIdentity(header, routed_user_idx) &&
           header.command_id == kCommandRequestReward &&
           header.charac_no != 0u && header.login_tick != 0u &&
           request.expected_return_expire_time != 0u &&
           request.reward_item_id != 0u &&
           request.reward_item_count != 0u &&
           request.reward_item_count <= static_cast<uint32_t>(
               oldsrv::config::kReturnUserRewardItemCountMaximum) &&
           request.reserved == 0u;
}

bool IsValidResultEnvelope(const Result& result) {
    const MessageHeader& header = result.header;
    if (header.magic != kMessageMagic ||
        header.version != kMessageVersion ||
        header.command_id != kCommandRequestReward ||
        header.operation_token == 0u || header.server_group < 0 ||
        header.server_group >= kMaximumServerGroupCount ||
        header.owner_user_idx < 0 || header.account_id == 0u ||
        header.charac_no == 0u || header.login_time == 0u ||
        header.login_tick == 0u || !IsKnownResult(result.result) ||
        !IsKnownState(result.reward_state) ||
        result.duplicate_replay > 1u || result.already_delivered > 1u ||
        result.reserved[0] != 0u || result.reserved[1] != 0u) {
        return false;
    }
    if (result.result == kResultSuccess) {
        return result.reward_state == kRewardStateReceived &&
               result.delivery_key != 0u &&
               result.return_expire_time != 0u &&
               result.reward_item_id != 0u &&
               result.reward_item_count != 0u;
    }
    return result.delivery_key == 0u && result.reward_item_id == 0u &&
           result.reward_item_count == 0u;
}

void InitializeResult(const Request& request, Result* result) {
    if (!result) return;
    memset(result, 0, sizeof(*result));
    result->header = request.header;
    result->result = kResultDatabaseFailure;
    result->reward_state =
        static_cast<uint8_t>(kRewardStateNotTarget);
}

bool IsValidEligibilityRequest(const EligibilityRequest& request,
                               int routed_user_idx) {
    return HasValidRoutedIdentity(request.header, routed_user_idx) &&
           request.header.command_id ==
               kInternalCommandPrepareEligibility &&
           request.header.charac_no == 0u &&
           request.header.login_tick == 0u &&
           request.proposed_return_expire_time != 0u &&
           request.reserved == 0u;
}

bool IsValidEligibilityResult(const EligibilityResult& result) {
    if (!HasValidRoutedIdentity(result.header,
                                result.header.owner_user_idx) ||
        result.header.command_id !=
            kInternalCommandPrepareEligibility ||
        result.header.charac_no != 0u || result.header.login_tick != 0u ||
        !IsKnownResult(result.result) ||
        !IsKnownState(result.reward_state) || result.reserved != 0u) {
        return false;
    }
    if (result.result == kResultSuccess) {
        return (result.reward_state == kRewardStateEligible ||
                result.reward_state == kRewardStateReceived) &&
               result.return_expire_time != 0u;
    }
    return result.reward_state == kRewardStateNotTarget &&
           result.return_expire_time == 0u;
}

void InitializeEligibilityResult(const EligibilityRequest& request,
                                 EligibilityResult* result) {
    if (!result) return;
    memset(result, 0, sizeof(*result));
    result->header = request.header;
    result->result = kResultDatabaseFailure;
    result->reward_state =
        static_cast<uint8_t>(kRewardStateNotTarget);
}

}  // namespace return_user_reward_db
