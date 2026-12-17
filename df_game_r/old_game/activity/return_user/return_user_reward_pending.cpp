#include "old_game/activity/return_user/return_user_reward_pending.h"

#include <chrono>
#include <limits>

namespace return_user_reward {
namespace {

bool SameSession(const return_user_reward_db::Request& left,
                 const return_user_reward_db::Request& right) {
    return left.header.server_group == right.header.server_group &&
           left.header.owner_user_idx == right.header.owner_user_idx &&
           left.header.account_id == right.header.account_id &&
           left.header.charac_no == right.header.charac_no &&
           left.header.login_time == right.header.login_time &&
           left.header.login_tick == right.header.login_tick;
}

bool SameClientRequest(const return_user_reward_db::Request& left,
                       const return_user_reward_db::Request& right) {
    return left.expected_return_expire_time ==
               right.expected_return_expire_time &&
           left.reward_item_id == right.reward_item_id &&
           left.reward_item_count == right.reward_item_count;
}

bool ResultMatchesRequest(const return_user_reward_db::Result& result,
                          const return_user_reward_db::Request& request) {
    const return_user_reward_db::MessageHeader& header = result.header;
    return header.operation_token == request.header.operation_token &&
           header.server_group == request.header.server_group &&
           header.owner_user_idx == request.header.owner_user_idx &&
           header.account_id == request.header.account_id &&
           header.charac_no == request.header.charac_no &&
           header.login_time == request.header.login_time &&
           header.login_tick == request.header.login_tick &&
           header.command_id == request.header.command_id &&
           (result.result != return_user_reward_db::kResultSuccess ||
            result.return_expire_time ==
                request.expected_return_expire_time);
}

uint64_t MonotonicMilliseconds() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

uint64_t MakeDeadline(uint64_t now) {
    const uint64_t timeout =
        static_cast<uint64_t>(kPendingRequestTimeoutMilliseconds);
    return now > (std::numeric_limits<uint64_t>::max)() - timeout
               ? (std::numeric_limits<uint64_t>::max)()
               : now + timeout;
}

}  // namespace

PendingRegistrationResult PendingRegistry::Register(
    const return_user_reward_db::Request& request) {
    return RegisterAt(request, MonotonicMilliseconds());
}

PendingRegistrationResult PendingRegistry::RegisterAt(
    const return_user_reward_db::Request& request,
    uint64_t monotonic_milliseconds) {
    if (!return_user_reward_db::IsValidRequest(
            request, request.header.owner_user_idx)) {
        return PENDING_REGISTRATION_INVALID;
    }
    PruneExpired(monotonic_milliseconds);
    PendingMap::iterator found =
        pending_.find(request.header.owner_user_idx);
    if (found == pending_.end()) {
        pending_.insert(std::make_pair(
            request.header.owner_user_idx,
            PendingEntry(request, MakeDeadline(monotonic_milliseconds))));
        return PENDING_REGISTRATION_ACCEPTED;
    }
    if (!SameSession(found->second.request, request)) {
        found->second = PendingEntry(
            request, MakeDeadline(monotonic_milliseconds));
        return PENDING_REGISTRATION_ACCEPTED;
    }
    if (found->second.request.header.operation_token ==
        request.header.operation_token) {
        return PENDING_REGISTRATION_INVALID;
    }
    if (!SameClientRequest(found->second.request, request)) {
        return PENDING_REGISTRATION_CONFLICT;
    }
    // Coalesce an active retry instead of replacing its correlation token and
    // amplifying FEATURE_DB_Q. Expired entries were pruned above, so a later
    // retry can safely acquire a fresh token.
    return PENDING_REGISTRATION_BUSY;
}

bool PendingRegistry::Cancel(int owner_user_idx,
                             uint64_t operation_token) {
    PendingMap::iterator found = pending_.find(owner_user_idx);
    if (found == pending_.end() ||
        found->second.request.header.operation_token != operation_token) {
        return false;
    }
    pending_.erase(found);
    return true;
}

bool PendingRegistry::Consume(
    const return_user_reward_db::Result& result,
    return_user_reward_db::Request* request) {
    if (!request ||
        !return_user_reward_db::IsValidResultEnvelope(result)) {
        return false;
    }
    PendingMap::iterator found =
        pending_.find(result.header.owner_user_idx);
    if (found == pending_.end() ||
        !ResultMatchesRequest(result, found->second.request)) {
        return false;
    }
    *request = found->second.request;
    pending_.erase(found);
    return true;
}

bool PendingRegistry::Has(int owner_user_idx) const {
    return pending_.find(owner_user_idx) != pending_.end();
}

void PendingRegistry::Clear() {
    pending_.clear();
}

void PendingRegistry::PruneExpired(uint64_t monotonic_milliseconds) {
    PendingMap::iterator current = pending_.begin();
    while (current != pending_.end()) {
        if (current->second.deadline_milliseconds <=
            monotonic_milliseconds) {
            PendingMap::iterator expired = current++;
            pending_.erase(expired);
        } else {
            ++current;
        }
    }
}

}  // namespace return_user_reward
