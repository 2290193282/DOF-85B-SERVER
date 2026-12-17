#include "old_game/activity/return_user/return_user_login_signal_gate.h"

namespace return_user_reward {
namespace {

bool IsValidSession(const ReturnUserLoginSignalSession& session) {
    return session.owner_user_idx >= 0 && session.server_group >= 0 &&
           session.account_id != 0u && session.charac_no != 0u &&
           session.login_time != 0u && session.login_tick != 0u;
}

bool IsSameSession(const ReturnUserLoginSignalSession& left,
                   const ReturnUserLoginSignalSession& right) {
    return left.owner_user_idx == right.owner_user_idx &&
           left.server_group == right.server_group &&
           left.account_id == right.account_id &&
           left.charac_no == right.charac_no &&
           left.login_time == right.login_time &&
           left.login_tick == right.login_tick &&
           left.unique_id == right.unique_id;
}

}  // namespace

ReturnUserLoginSignalSession::ReturnUserLoginSignalSession()
    : owner_user_idx(-1), server_group(-1), account_id(0u), charac_no(0u),
      login_time(0u), login_tick(0u), unique_id(0) {}

bool ReturnUserLoginSignalGate::TryReserve(
    const ReturnUserLoginSignalSession& session) {
    if (!IsValidSession(session)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    SessionMap::iterator found = sessions_.find(session.owner_user_idx);
    if (found != sessions_.end() && IsSameSession(found->second, session)) {
        return false;
    }
    sessions_[session.owner_user_idx] = session;
    return true;
}

bool ReturnUserLoginSignalGate::Cancel(
    const ReturnUserLoginSignalSession& session) {
    if (!IsValidSession(session)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    SessionMap::iterator found = sessions_.find(session.owner_user_idx);
    if (found == sessions_.end() ||
        !IsSameSession(found->second, session)) {
        return false;
    }
    sessions_.erase(found);
    return true;
}

bool ReturnUserLoginSignalGate::Has(
    const ReturnUserLoginSignalSession& session) const {
    if (!IsValidSession(session)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    SessionMap::const_iterator found = sessions_.find(
        session.owner_user_idx);
    return found != sessions_.end() &&
           IsSameSession(found->second, session);
}

void ReturnUserLoginSignalGate::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    sessions_.clear();
}

}  // namespace return_user_reward
