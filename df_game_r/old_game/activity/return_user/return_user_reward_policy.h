#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_POLICY_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_POLICY_H_

#include <stdint.h>

namespace return_user_reward {

enum { kReturnUserEligibilityDurationSeconds = 14 * 24 * 60 * 60 };

struct ReturnUserClientSnapshot {
    ReturnUserClientSnapshot()
        : remaining_seconds(0u), reward_state(0u),
          schedule_expiry(false) {}
    uint32_t remaining_seconds;
    uint8_t reward_state;
    bool schedule_expiry;
};

// Evaluates the PVF-owned inactivity threshold without adding epoch seconds
// in a narrow signed type. The strict boundary preserves the official 0828
// server consumer; the DNF12 client does not expose this server-side choice.
bool HasReachedInactivityThreshold(int32_t last_play_time,
                                   int32_t current_time,
                                   uint32_t inactive_days);
bool TryCalculateEligibilityExpireTime(int32_t current_time,
                                       uint32_t duration_seconds,
                                       int32_t* expire_time);

// Produces the joint NOTI304/NOTI565 view. No snapshot is publishable before
// character-ready or while the account eligibility prepare is pending.
bool TryBuildClientSnapshot(bool character_ready,
                            bool eligibility_pending,
                            bool is_return_user,
                            bool first_reward_available,
                            int32_t current_time,
                            int32_t expire_time,
                            ReturnUserClientSnapshot* snapshot);

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_REWARD_POLICY_H_
