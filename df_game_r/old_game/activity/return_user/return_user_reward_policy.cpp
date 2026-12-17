#include "old_game/activity/return_user/return_user_reward_policy.h"

#include <limits.h>

#include "old_data/db/event/return_user_reward_db_contract.h"

namespace return_user_reward {

bool HasReachedInactivityThreshold(int32_t last_play_time,
                                   int32_t current_time,
                                   uint32_t inactive_days) {
    if (last_play_time <= 0 || current_time <= last_play_time ||
        inactive_days == 0u) {
        return false;
    }
    const uint64_t elapsed_seconds =
        static_cast<uint64_t>(static_cast<uint32_t>(current_time)) -
        static_cast<uint64_t>(static_cast<uint32_t>(last_play_time));
    const uint64_t required_seconds =
        static_cast<uint64_t>(inactive_days) * 86400u;
    return elapsed_seconds > required_seconds;
}

bool TryCalculateEligibilityExpireTime(int32_t current_time,
                                       uint32_t duration_seconds,
                                       int32_t* expire_time) {
    if (!expire_time || current_time <= 0 || duration_seconds == 0u ||
        duration_seconds > static_cast<uint32_t>(INT_MAX) ||
        current_time > INT_MAX - static_cast<int32_t>(duration_seconds)) {
        return false;
    }
    *expire_time = current_time + static_cast<int32_t>(duration_seconds);
    return true;
}

bool TryBuildClientSnapshot(bool character_ready,
                            bool eligibility_pending,
                            bool is_return_user,
                            bool first_reward_available,
                            int32_t current_time,
                            int32_t expire_time,
                            ReturnUserClientSnapshot* snapshot) {
    if (!snapshot || !character_ready || eligibility_pending ||
        current_time <= 0) {
        return false;
    }
    *snapshot = ReturnUserClientSnapshot();
    if (!is_return_user || expire_time <= current_time) return true;
    snapshot->remaining_seconds = static_cast<uint32_t>(
        expire_time - current_time);
    snapshot->reward_state = static_cast<uint8_t>(
        first_reward_available
            ? return_user_reward_db::kRewardStateEligible
            : return_user_reward_db::kRewardStateReceived);
    snapshot->schedule_expiry = true;
    return true;
}

}  // namespace return_user_reward
