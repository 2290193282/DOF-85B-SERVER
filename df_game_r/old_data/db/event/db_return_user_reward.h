#ifndef OLDSRV_OLD_DATA_DB_EVENT_DB_RETURN_USER_REWARD_H_
#define OLDSRV_OLD_DATA_DB_EVENT_DB_RETURN_USER_REWARD_H_

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_data/db/event/return_user_reward_db_contract.h"

class Stream;

namespace return_user_reward_db {

class DBReturnUserReward : public TaiwanInterfaceDBDispatcher {
public:
    DBReturnUserReward();
    virtual ~DBReturnUserReward();
    virtual int dispatch(int signal, int user_idx, Stream* stream);

    static bool QueueRequest(int user_idx, const Request& request);
    static bool QueueEligibilityRequest(
        int user_idx, const EligibilityRequest& request);
};

#if defined(__i386__)
static_assert(sizeof(DBReturnUserReward) == 0x08u,
              "return-user reward DB owner must preserve base ABI");
#endif

}  // namespace return_user_reward_db

#endif  // OLDSRV_OLD_DATA_DB_EVENT_DB_RETURN_USER_REWARD_H_
