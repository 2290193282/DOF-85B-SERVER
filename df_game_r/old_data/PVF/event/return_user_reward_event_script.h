#ifndef OLDSRV_OLD_DATA_PVF_EVENT_RETURN_USER_REWARD_EVENT_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_EVENT_RETURN_USER_REWARD_EVENT_SCRIPT_H_

#include <stdint.h>

namespace return_user_reward {

// DNF12 Event/ReturnUserRewardEvent.evt policy.  Keep this reconstruction
// outside stReturnUserRewardScript: that legacy object is an original
// CDataManager child whose i386 size and every following offset are fixed.
struct ReturnUserRewardEventConfig {
    ReturnUserRewardEventConfig();

    void clear();
    bool isValid() const;

    uint32_t inactive_days;
    uint32_t return_reward_item_id;
    uint32_t return_reward_item_count;
    uint32_t newbie_registration_date;
    uint32_t newbie_reward_item_id;
    uint32_t newbie_reward_item_count;
};

static_assert(sizeof(ReturnUserRewardEventConfig) == 0x18u,
              "return-user event policy tail ABI changed");

// Parses the complete target schema through the official RDAR lexer.  The
// import is transactional and fail-closed: duplicate, missing, unknown or
// malformed fields leave output unchanged.
bool ImportReturnUserRewardEventConfig(
    const char* directory,
    const char* filename,
    ReturnUserRewardEventConfig* output);

}  // namespace return_user_reward

#endif  // OLDSRV_OLD_DATA_PVF_EVENT_RETURN_USER_REWARD_EVENT_SCRIPT_H_
