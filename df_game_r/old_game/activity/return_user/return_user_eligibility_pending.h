#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_ELIGIBILITY_PENDING_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_ELIGIBILITY_PENDING_H_

#include <stdint.h>
#include <cstddef>
#include <map>
#include <mutex>

#include "old_data/db/event/return_user_reward_db_contract.h"

namespace return_user_reward {

enum EligibilityPendingRegistrationResult {
    ELIGIBILITY_PENDING_ACCEPTED = 0,
    ELIGIBILITY_PENDING_CONFLICT = 1,
    ELIGIBILITY_PENDING_INVALID = 2,
    ELIGIBILITY_PENDING_BUSY = 3,
};

enum EligibilityPendingRecoveryResult {
    ELIGIBILITY_RECOVERY_NONE = 0,
    ELIGIBILITY_RECOVERY_WAITING = 1,
    ELIGIBILITY_RECOVERY_READY = 2,
    ELIGIBILITY_RECOVERY_INVALID = 3,
};

enum { kEligibilityPrepareTimeoutMilliseconds = 30000 };
enum {
    kEligibilityPrepareMaximumBackoffMilliseconds = 900000,
    kEligibilityPrepareJitterMilliseconds = 7000,
    kEligibilityPrepareMaximumBackoffExponent = 5,
};

// Login/dispatch-thread owner for the account-only eligibility prepare. It
// never retains CUser. Distinct account-login sessions may coexist under a
// reused routed UID; each exact session still has at most one active prepare.
class EligibilityPendingRegistry {
public:
    EligibilityPendingRegistrationResult Register(
        const return_user_reward_db::EligibilityRequest& request);
    EligibilityPendingRegistrationResult RegisterAt(
        const return_user_reward_db::EligibilityRequest& request,
        uint64_t monotonic_milliseconds);
    bool Cancel(int owner_user_idx, uint64_t operation_token);
    bool Consume(
        const return_user_reward_db::EligibilityResult& result,
        return_user_reward_db::EligibilityRequest* request);
    bool ConsumeOrRetainDatabaseFailure(
        const return_user_reward_db::EligibilityResult& result,
        uint64_t replacement_operation_token,
        return_user_reward_db::EligibilityRequest* request,
        bool* retained_for_retry);
    EligibilityPendingRecoveryResult PrepareRetry(
        int owner_user_idx, int server_group, uint32_t account_id,
        uint32_t login_time, uint64_t replacement_operation_token,
        return_user_reward_db::EligibilityRequest* request);
    EligibilityPendingRecoveryResult PrepareRetryAt(
        int owner_user_idx, int server_group, uint32_t account_id,
        uint32_t login_time, uint64_t replacement_operation_token,
        uint64_t monotonic_milliseconds,
        return_user_reward_db::EligibilityRequest* request);
    bool Has(int owner_user_idx) const;
    bool HasSession(int owner_user_idx, int server_group,
                    uint32_t account_id, uint32_t login_time) const;
    bool HasAccount(uint32_t account_id) const;
    size_t CancelAccount(uint32_t account_id);
    void Clear();

private:
    struct PendingEntry {
        PendingEntry(
            const return_user_reward_db::EligibilityRequest& value,
            uint64_t deadline)
            : request(value), deadline_milliseconds(deadline),
              retry_attempt(0u) {}

        return_user_reward_db::EligibilityRequest request;
        uint64_t deadline_milliseconds;
        uint32_t retry_attempt;
    };

    // A routed UID may be reused before an old DB result arrives. Keep every
    // distinct account-login session so a new user cannot overwrite the old
    // account's durable eligibility/last-play intent.
    typedef std::multimap<int, PendingEntry> PendingMap;
    mutable std::mutex mutex_;
    PendingMap pending_;
};

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_ELIGIBILITY_PENDING_H_
