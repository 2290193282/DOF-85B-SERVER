#include "old_game/activity/return_user/return_user_eligibility_pending.h"

#include <chrono>
#include <limits>
#include <utility>

namespace return_user_reward {
namespace {

uint64_t MonotonicMilliseconds() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

uint64_t MakeRetryDelayMilliseconds(int owner_user_idx,
                                    uint64_t operation_token,
                                    uint32_t retry_attempt) {
    const uint32_t exponent =
        retry_attempt >
                static_cast<uint32_t>(
                    kEligibilityPrepareMaximumBackoffExponent)
            ? static_cast<uint32_t>(
                  kEligibilityPrepareMaximumBackoffExponent)
            : retry_attempt;
    uint64_t delay =
        static_cast<uint64_t>(kEligibilityPrepareTimeoutMilliseconds)
        << exponent;
    const uint64_t jitter_limit =
        static_cast<uint64_t>(kEligibilityPrepareJitterMilliseconds);
    const uint64_t maximum = static_cast<uint64_t>(
        kEligibilityPrepareMaximumBackoffMilliseconds);
    if (delay > maximum - jitter_limit) delay = maximum - jitter_limit;
    const uint64_t mixed = operation_token ^
        (static_cast<uint64_t>(static_cast<uint32_t>(owner_user_idx))
         * 0x9E3779B97F4A7C15ULL);
    return delay + mixed % (jitter_limit + 1u);
}

uint64_t MakeDeadline(uint64_t now, int owner_user_idx,
                      uint64_t operation_token,
                      uint32_t retry_attempt) {
    const uint64_t timeout = MakeRetryDelayMilliseconds(
        owner_user_idx, operation_token, retry_attempt);
    return now > (std::numeric_limits<uint64_t>::max)() - timeout
               ? (std::numeric_limits<uint64_t>::max)()
               : now + timeout;
}

bool SameSession(
    const return_user_reward_db::EligibilityRequest& left,
    const return_user_reward_db::EligibilityRequest& right) {
    return left.header.server_group == right.header.server_group &&
           left.header.owner_user_idx == right.header.owner_user_idx &&
           left.header.account_id == right.header.account_id &&
           left.header.login_time == right.header.login_time &&
           left.header.login_tick == right.header.login_tick;
}

bool MatchesSessionIdentity(
    const return_user_reward_db::EligibilityRequest& request,
    int owner_user_idx, int server_group, uint32_t account_id,
    uint32_t login_time) {
    return request.header.owner_user_idx == owner_user_idx &&
           request.header.server_group == server_group &&
           request.header.account_id == account_id &&
           request.header.login_time == login_time &&
           request.header.login_tick == 0u;
}

bool ResultMatchesRequest(
    const return_user_reward_db::EligibilityResult& result,
    const return_user_reward_db::EligibilityRequest& request) {
    const return_user_reward_db::MessageHeader& header = result.header;
    return header.operation_token == request.header.operation_token &&
           header.server_group == request.header.server_group &&
           header.owner_user_idx == request.header.owner_user_idx &&
           header.account_id == request.header.account_id &&
           header.charac_no == 0u && header.login_time ==
               request.header.login_time &&
           header.login_tick == request.header.login_tick &&
           header.command_id == request.header.command_id &&
           (result.result != return_user_reward_db::kResultSuccess ||
            result.return_expire_time ==
                request.proposed_return_expire_time);
}

}  // namespace

EligibilityPendingRegistrationResult EligibilityPendingRegistry::Register(
    const return_user_reward_db::EligibilityRequest& request) {
    return RegisterAt(request, MonotonicMilliseconds());
}

EligibilityPendingRegistrationResult EligibilityPendingRegistry::RegisterAt(
    const return_user_reward_db::EligibilityRequest& request,
    uint64_t monotonic_milliseconds) {
    if (!return_user_reward_db::IsValidEligibilityRequest(
            request, request.header.owner_user_idx)) {
        return ELIGIBILITY_PENDING_INVALID;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::pair<PendingMap::iterator, PendingMap::iterator> range =
        pending_.equal_range(request.header.owner_user_idx);
    PendingMap::iterator found = range.second;
    for (PendingMap::iterator current = range.first;
         current != range.second; ++current) {
        if (SameSession(current->second.request, request)) {
            found = current;
            break;
        }
    }
    if (found == range.second) {
        pending_.insert(std::make_pair(
            request.header.owner_user_idx,
            PendingEntry(
                request,
                MakeDeadline(monotonic_milliseconds,
                             request.header.owner_user_idx,
                             request.header.operation_token, 0u))));
        return ELIGIBILITY_PENDING_ACCEPTED;
    }
    if (found->second.deadline_milliseconds <= monotonic_milliseconds) {
        found->second = PendingEntry(
            request,
            MakeDeadline(monotonic_milliseconds,
                         request.header.owner_user_idx,
                         request.header.operation_token, 0u));
        return ELIGIBILITY_PENDING_ACCEPTED;
    }
    if (found->second.request.header.operation_token ==
        request.header.operation_token) {
        return ELIGIBILITY_PENDING_INVALID;
    }
    if (found->second.request.proposed_return_expire_time !=
        request.proposed_return_expire_time) {
        return ELIGIBILITY_PENDING_CONFLICT;
    }
    return ELIGIBILITY_PENDING_BUSY;
}

bool EligibilityPendingRegistry::Cancel(int owner_user_idx,
                                        uint64_t operation_token) {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::pair<PendingMap::iterator, PendingMap::iterator> range =
        pending_.equal_range(owner_user_idx);
    for (PendingMap::iterator found = range.first;
         found != range.second; ++found) {
        if (found->second.request.header.operation_token == operation_token) {
            pending_.erase(found);
            return true;
        }
    }
    return false;
}

bool EligibilityPendingRegistry::Consume(
    const return_user_reward_db::EligibilityResult& result,
    return_user_reward_db::EligibilityRequest* request) {
    if (!request ||
        !return_user_reward_db::IsValidEligibilityResult(result)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::pair<PendingMap::iterator, PendingMap::iterator> range =
        pending_.equal_range(result.header.owner_user_idx);
    PendingMap::iterator found = range.second;
    for (PendingMap::iterator current = range.first;
         current != range.second; ++current) {
        if (ResultMatchesRequest(result, current->second.request)) {
            found = current;
            break;
        }
    }
    if (found == range.second) return false;
    *request = found->second.request;
    pending_.erase(found);
    return true;
}

bool EligibilityPendingRegistry::ConsumeOrRetainDatabaseFailure(
    const return_user_reward_db::EligibilityResult& result,
    uint64_t replacement_operation_token,
    return_user_reward_db::EligibilityRequest* request,
    bool* retained_for_retry) {
    if (!request || !retained_for_retry ||
        replacement_operation_token == 0u ||
        !return_user_reward_db::IsValidEligibilityResult(result)) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::pair<PendingMap::iterator, PendingMap::iterator> range =
        pending_.equal_range(result.header.owner_user_idx);
    PendingMap::iterator found = range.second;
    for (PendingMap::iterator current = range.first;
         current != range.second; ++current) {
        if (ResultMatchesRequest(result, current->second.request)) {
            found = current;
            break;
        }
    }
    if (found == range.second) return false;
    *retained_for_retry =
        result.result == return_user_reward_db::kResultDatabaseFailure;
    if (*retained_for_retry) {
        if (found->second.retry_attempt <
            static_cast<uint32_t>(
                kEligibilityPrepareMaximumBackoffExponent)) {
            ++found->second.retry_attempt;
        }
        found->second.request.header.operation_token =
            replacement_operation_token;
        found->second.deadline_milliseconds = MakeDeadline(
            MonotonicMilliseconds(),
            found->second.request.header.owner_user_idx,
            replacement_operation_token,
            found->second.retry_attempt);
        *request = found->second.request;
        return true;
    }
    *request = found->second.request;
    pending_.erase(found);
    return true;
}

EligibilityPendingRecoveryResult
EligibilityPendingRegistry::PrepareRetry(
    int owner_user_idx, int server_group, uint32_t account_id,
    uint32_t login_time, uint64_t replacement_operation_token,
    return_user_reward_db::EligibilityRequest* request) {
    return PrepareRetryAt(owner_user_idx, server_group, account_id,
                          login_time, replacement_operation_token,
                          MonotonicMilliseconds(), request);
}

EligibilityPendingRecoveryResult
EligibilityPendingRegistry::PrepareRetryAt(
    int owner_user_idx, int server_group, uint32_t account_id,
    uint32_t login_time, uint64_t replacement_operation_token,
    uint64_t monotonic_milliseconds,
    return_user_reward_db::EligibilityRequest* request) {
    if (!request || owner_user_idx < 0 || server_group < 0 ||
        account_id == 0u || login_time == 0u ||
        replacement_operation_token == 0u) {
        return ELIGIBILITY_RECOVERY_INVALID;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::pair<PendingMap::iterator, PendingMap::iterator> range =
        pending_.equal_range(owner_user_idx);
    PendingMap::iterator found = range.second;
    for (PendingMap::iterator current = range.first;
         current != range.second; ++current) {
        if (MatchesSessionIdentity(current->second.request, owner_user_idx,
                                   server_group, account_id, login_time)) {
            found = current;
            break;
        }
    }
    if (found == range.second) return ELIGIBILITY_RECOVERY_NONE;
    if (found->second.deadline_milliseconds > monotonic_milliseconds) {
        return ELIGIBILITY_RECOVERY_WAITING;
    }

    if (found->second.retry_attempt <
        static_cast<uint32_t>(
            kEligibilityPrepareMaximumBackoffExponent)) {
        ++found->second.retry_attempt;
    }
    found->second.request.header.operation_token =
        replacement_operation_token;
    found->second.deadline_milliseconds = MakeDeadline(
        monotonic_milliseconds,
        found->second.request.header.owner_user_idx,
        replacement_operation_token,
        found->second.retry_attempt);
    if (!return_user_reward_db::IsValidEligibilityRequest(
            found->second.request, owner_user_idx)) {
        pending_.erase(found);
        return ELIGIBILITY_RECOVERY_INVALID;
    }
    *request = found->second.request;
    return ELIGIBILITY_RECOVERY_READY;
}

bool EligibilityPendingRegistry::Has(int owner_user_idx) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return pending_.find(owner_user_idx) != pending_.end();
}

bool EligibilityPendingRegistry::HasSession(
    int owner_user_idx, int server_group, uint32_t account_id,
    uint32_t login_time) const {
    if (owner_user_idx < 0 || server_group < 0 || account_id == 0u ||
        login_time == 0u) {
        return false;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const std::pair<PendingMap::const_iterator,
                    PendingMap::const_iterator> range =
        pending_.equal_range(owner_user_idx);
    for (PendingMap::const_iterator current = range.first;
         current != range.second; ++current) {
        if (MatchesSessionIdentity(current->second.request, owner_user_idx,
                                   server_group, account_id, login_time)) {
            return true;
        }
    }
    return false;
}

bool EligibilityPendingRegistry::HasAccount(uint32_t account_id) const {
    if (account_id == 0u) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (PendingMap::const_iterator current = pending_.begin();
         current != pending_.end(); ++current) {
        if (current->second.request.header.account_id == account_id) {
            return true;
        }
    }
    return false;
}

size_t EligibilityPendingRegistry::CancelAccount(uint32_t account_id) {
    if (account_id == 0u) return 0u;
    std::lock_guard<std::mutex> lock(mutex_);
    size_t removed = 0u;
    PendingMap::iterator current = pending_.begin();
    while (current != pending_.end()) {
        if (current->second.request.header.account_id == account_id) {
            PendingMap::iterator stale = current++;
            pending_.erase(stale);
            ++removed;
        } else {
            ++current;
        }
    }
    return removed;
}

void EligibilityPendingRegistry::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.clear();
}

}  // namespace return_user_reward
