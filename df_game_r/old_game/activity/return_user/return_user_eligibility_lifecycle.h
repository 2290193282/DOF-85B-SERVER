#ifndef OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_ELIGIBILITY_LIFECYCLE_H_
#define OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_ELIGIBILITY_LIFECYCLE_H_

#include <stdint.h>

namespace return_user_reward {

// While a derived 90-day eligibility intent has not reached durable account
// storage, logout/save must preserve member_login.last_play_time.  Otherwise
// a transient queue/database failure would erase the evidence needed to
// reconstruct the same intent on the next login.
bool ShouldPreserveAccountLastPlayTime(uint32_t account_id);

// A login row loaded from return_user is already durable authority even when
// the prior DISPATCH_Q acknowledgement was lost.  Clear every stale routed
// UID intent for this account before normal save/logout resumes.
void ResolveAccountEligibilityIntent(uint32_t account_id);

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_RETURN_USER_RETURN_USER_ELIGIBILITY_LIFECYCLE_H_
