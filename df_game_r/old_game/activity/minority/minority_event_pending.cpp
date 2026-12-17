#include "old_game/activity/minority/minority_event_pending.h"

namespace activity {
namespace minority {
namespace {

bool SameSession(const minority_event_db::Request& left,
                 const minority_event_db::Request& right) {
    return left.header.server_group == right.header.server_group &&
           left.header.owner_user_idx == right.header.owner_user_idx &&
           left.header.account_id == right.header.account_id &&
           left.header.charac_no == right.header.charac_no &&
           left.header.login_time == right.header.login_time &&
           left.header.login_tick == right.header.login_tick;
}

bool SameClientRequest(const minority_event_db::Request& left,
                       const minority_event_db::Request& right) {
    return left.header.operation == right.header.operation &&
           left.header.command_id == right.header.command_id &&
           left.question_sequence == right.question_sequence &&
           left.selected_choice == right.selected_choice;
}

bool ResultMatchesRequest(const minority_event_db::Result& result,
                          const minority_event_db::Request& request) {
    const minority_event_db::MessageHeader& header = result.header;
    return header.operation_token == request.header.operation_token &&
           header.server_group == request.header.server_group &&
           header.owner_user_idx == request.header.owner_user_idx &&
           header.account_id == request.header.account_id &&
           header.charac_no == request.header.charac_no &&
           header.login_time == request.header.login_time &&
           header.login_tick == request.header.login_tick &&
           header.operation == request.header.operation &&
           header.command_id == request.header.command_id &&
           (header.operation != minority_event_db::kOperationQuestionAnswer ||
            (result.question_sequence == request.question_sequence &&
             result.selected_choice == request.selected_choice));
}

}  // namespace

PendingRegistrationResult MinorityEventPendingRegistry::Register(
    const minority_event_db::Request& request) {
    if (!minority_event_db::IsValidRequest(
            request, request.header.owner_user_idx)) {
        return PENDING_REGISTRATION_INVALID;
    }
    PendingMap::iterator found =
        pending_.find(request.header.owner_user_idx);
    if (found == pending_.end()) {
        pending_[request.header.owner_user_idx] = request;
        return PENDING_REGISTRATION_ACCEPTED;
    }
    if (!SameSession(found->second, request)) {
        // The routing UID was recycled.  Replace the stale session owner; its
        // later result cannot pass the new login_time/login_tick/token tuple.
        found->second = request;
        return PENDING_REGISTRATION_ACCEPTED;
    }
    if (!SameClientRequest(found->second, request)) {
        return PENDING_REGISTRATION_CONFLICT;
    }
    if (found->second.header.operation_token ==
        request.header.operation_token) {
        return PENDING_REGISTRATION_INVALID;
    }
    // Same-request replay after a dropped result gets a fresh identity.
    found->second = request;
    return PENDING_REGISTRATION_ACCEPTED;
}

bool MinorityEventPendingRegistry::Cancel(
    int owner_user_idx, uint64_t operation_token) {
    PendingMap::iterator found = pending_.find(owner_user_idx);
    if (found == pending_.end() ||
        found->second.header.operation_token != operation_token) {
        return false;
    }
    pending_.erase(found);
    return true;
}

bool MinorityEventPendingRegistry::Consume(
    const minority_event_db::Result& result,
    minority_event_db::Request* request) {
    if (!request || !minority_event_db::IsValidResultEnvelope(result)) {
        return false;
    }
    PendingMap::iterator found =
        pending_.find(result.header.owner_user_idx);
    if (found == pending_.end() ||
        !ResultMatchesRequest(result, found->second)) {
        return false;
    }
    *request = found->second;
    pending_.erase(found);
    return true;
}

bool MinorityEventPendingRegistry::Has(int owner_user_idx) const {
    return pending_.find(owner_user_idx) != pending_.end();
}

void MinorityEventPendingRegistry::Clear() {
    pending_.clear();
}

}  // namespace minority
}  // namespace activity
