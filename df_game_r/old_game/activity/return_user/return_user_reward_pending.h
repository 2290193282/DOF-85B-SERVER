#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_PENDING_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_PENDING_H_

#include <stdint.h>
#include <map>

#include "old_data/db/event/return_user_reward_db_contract.h"

namespace return_user_reward {

enum PendingRegistrationResult {
    PENDING_REGISTRATION_ACCEPTED = 0,
    PENDING_REGISTRATION_CONFLICT = 1,
    PENDING_REGISTRATION_INVALID = 2,
    PENDING_REGISTRATION_BUSY = 3,
};

enum { kPendingRequestTimeoutMilliseconds = 30000 };

// Dispatch-thread owner.  It never retains CUser; every DB result must match
// the live UID/session tuple and the non-reusable operation token.
class PendingRegistry {
public:
    PendingRegistrationResult Register(
        const return_user_reward_db::Request& request);
    PendingRegistrationResult RegisterAt(
        const return_user_reward_db::Request& request,
        uint64_t monotonic_milliseconds);
    bool Cancel(int owner_user_idx, uint64_t operation_token);
    bool Consume(const return_user_reward_db::Result& result,
                 return_user_reward_db::Request* request);
    bool Has(int owner_user_idx) const;
    void Clear();

private:
    struct PendingEntry {
        PendingEntry(const return_user_reward_db::Request& value,
                     uint64_t deadline)
            : request(value), deadline_milliseconds(deadline) {}

        return_user_reward_db::Request request;
        uint64_t deadline_milliseconds;
    };

    typedef std::map<int, PendingEntry> PendingMap;
    void PruneExpired(uint64_t monotonic_milliseconds);
    PendingMap pending_;
};

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_PENDING_H_
