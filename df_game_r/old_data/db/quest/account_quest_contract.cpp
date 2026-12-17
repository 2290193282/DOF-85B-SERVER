#include "old_data/db/quest/account_quest_contract.h"

#include <cstring>

namespace account_quest_db {
namespace {

bool IsKnownOperation(uint8_t operation) {
    return operation >= kOperationLoad && operation <= kOperationAcknowledge;
}

bool IsKnownResult(uint8_t result) {
    return result <= kResultFeatureDisabled || result == kResultDatabaseFailure;
}

bool IsZero(const uint8_t* bytes, unsigned int count) {
    if (!bytes) return false;
    for (unsigned int index = 0u; index < count; ++index) {
        if (bytes[index] != 0u) return false;
    }
    return true;
}

bool IsKnownState(uint8_t state) {
    return state <= kStateCleared;
}

uint16_t CommandForOperation(uint8_t operation) {
    switch (operation) {
        case kOperationAccept: return 31u;
        case kOperationGiveup: return 32u;
        case kOperationTrigger: return 33u;
        case kOperationFinish: return 34u;
        default: return 0u;
    }
}

}  // namespace

bool IsValidHeader(const MessageHeader& header, uint8_t operation) {
    return IsKnownOperation(operation) && header.magic == kMessageMagic &&
           header.version == kMessageVersion &&
           header.operation == operation && header.reserved_07 == 0u &&
           header.operation_token != 0u && header.server_group >= 0 &&
           header.server_group < 18 && header.owner_user_idx >= 0 &&
           header.session_increment_id != 0u &&
           header.session_increment_id <= 0xffffu &&
           header.account_id != 0u && header.charac_no != 0u &&
           header.reserved_26 == 0u;
}

bool IsValidLoadRequest(const LoadRequest& request, int routed_user_idx) {
    return IsValidHeader(request.header, kOperationLoad) &&
           request.header.owner_user_idx == routed_user_idx &&
           request.header.command_id == kInternalCommandLoad;
}

bool IsValidLoadResult(const LoadResult& result) {
    if (!IsValidHeader(result.header, kOperationLoad) ||
        result.header.command_id != kInternalCommandLoad ||
        !IsKnownResult(result.result) ||
        !IsZero(result.reserved_29, sizeof(result.reserved_29)) ||
        result.record_count > kMaximumStateRecords ||
        result.reserved_36 != 0u) {
        return false;
    }
    if (result.owner_revision == 0u && result.record_count != 0u) {
        return false;
    }
    uint32_t previous_quest = 0u;
    for (uint16_t index = 0u; index < result.record_count; ++index) {
        const StateRecord& record = result.records[index];
        if (record.quest_index == 0u || record.quest_index > 29999u ||
            record.quest_index <= previous_quest ||
            (record.state != kStateActive && record.state != kStateCleared) ||
            !IsZero(record.reserved_05, sizeof(record.reserved_05)) ||
            record.revision == 0u ||
            record.revision > result.owner_revision ||
            (record.state == kStateCleared && record.trigger_value != 0u)) {
            return false;
        }
        previous_quest = record.quest_index;
    }
    for (uint16_t index = result.record_count;
         index < kMaximumStateRecords; ++index) {
        StateRecord zero;
        std::memset(&zero, 0, sizeof(zero));
        if (std::memcmp(&result.records[index], &zero, sizeof(zero)) != 0) {
            return false;
        }
    }
    return result.result == kResultSuccess || result.record_count == 0u;
}

bool IsValidMutationRequest(const MutationRequest& request,
                            int routed_user_idx) {
    const uint8_t operation = request.header.operation;
    if (operation < kOperationAccept || operation > kOperationFinish ||
        !IsValidHeader(request.header, operation) ||
        request.header.owner_user_idx != routed_user_idx ||
        request.header.command_id != CommandForOperation(operation) ||
        request.quest_index == 0u || request.quest_index > 29999u ||
        request.expected_owner_revision >= UINT64_MAX - 1u ||
        request.expected_state_revision == UINT64_MAX ||
        !IsKnownState(request.expected_state) ||
        !IsKnownState(request.desired_state) ||
        request.collision_count > kMaximumCollisionQuests) {
        return false;
    }
    for (uint16_t index = 0u; index < request.collision_count; ++index) {
        if (request.collision_quest_indices[index] == 0u ||
            request.collision_quest_indices[index] > 29999u ||
            request.collision_quest_indices[index] == request.quest_index ||
            (index > 0u && request.collision_quest_indices[index] <=
                               request.collision_quest_indices[index - 1u])) {
            return false;
        }
    }
    for (uint16_t index = request.collision_count;
         index < kMaximumCollisionQuests; ++index) {
        if (request.collision_quest_indices[index] != 0u) return false;
    }
    const bool reward_is_zero = IsZero(request.reward_fingerprint, 32u);
    if (operation == kOperationAccept) {
        return request.expected_state == kStateAbsent &&
               request.desired_state == kStateActive &&
               request.expected_state_revision == 0u && reward_is_zero;
    }
    if (operation == kOperationTrigger) {
        return request.expected_state == kStateActive &&
               request.desired_state == kStateActive &&
               request.expected_state_revision != 0u &&
               request.collision_count == 0u && reward_is_zero;
    }
    if (operation == kOperationGiveup) {
        return request.expected_state == kStateActive &&
               request.desired_state == kStateAbsent &&
               request.expected_state_revision != 0u &&
               request.desired_trigger_value == 0u &&
               request.collision_count == 0u && reward_is_zero;
    }
    return operation == kOperationFinish &&
           request.expected_state == kStateActive &&
           request.desired_state == kStateCleared &&
           request.expected_state_revision != 0u &&
           request.desired_trigger_value == 0u &&
           request.collision_count == 0u && !reward_is_zero;
}

bool IsValidMutationResult(const MutationResult& result) {
    return result.header.operation >= kOperationAccept &&
           result.header.operation <= kOperationFinish &&
           IsValidHeader(result.header, result.header.operation) &&
           IsKnownResult(result.result) && IsKnownState(result.state) &&
           result.duplicate_replay <= 1u && result.reserved_2b == 0u &&
           result.header.command_id ==
               CommandForOperation(result.header.operation) &&
           result.quest_index != 0u && result.quest_index <= 29999u &&
           (result.result != kResultSuccess ||
            (result.owner_revision != 0u &&
             result.owner_revision != UINT64_MAX &&
             ((result.state == kStateAbsent &&
               result.state_revision == 0u &&
               result.trigger_value == 0u) ||
              (result.state != kStateAbsent &&
               result.state_revision != 0u))));
}

bool IsValidAcknowledgeRequest(const AcknowledgeRequest& request,
                               int routed_user_idx) {
    return IsValidHeader(request.header, kOperationAcknowledge) &&
           request.header.owner_user_idx == routed_user_idx &&
           request.header.command_id == kInternalCommandAcknowledge &&
           IsZero(request.reserved_29, sizeof(request.reserved_29)) &&
           ((request.applied_operation == kOperationLoad &&
             request.quest_index == 0u) ||
            (request.applied_operation >= kOperationAccept &&
             request.applied_operation <= kOperationGiveup &&
             request.quest_index != 0u &&
             request.quest_index <= 29999u &&
             request.projected_owner_revision != 0u));
}

}  // namespace account_quest_db
