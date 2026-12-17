#ifndef OLDSRV_OLD_DATA_DB_QUEST_ACCOUNT_QUEST_STATE_H_
#define OLDSRV_OLD_DATA_DB_QUEST_ACCOUNT_QUEST_STATE_H_

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_data/db/quest/account_quest_contract.h"

class Stream;

namespace account_quest_db {

// Sole FEATURE_DB_Q owner for outer 846 / inner 37.  The gameplay side never
// reads SQL and the worker never dereferences gameplay pointers.
class DBAccountQuestState : public TaiwanInterfaceDBDispatcher {
public:
    DBAccountQuestState();
    virtual ~DBAccountQuestState();
    virtual int dispatch(int signal, int user_idx, Stream* stream);

    static bool QueueLoad(const LoadRequest& request);
    static bool QueueMutation(const MutationRequest& request);
    static bool QueueAcknowledge(const AcknowledgeRequest& request);
};

}  // namespace account_quest_db

#endif  // OLDSRV_OLD_DATA_DB_QUEST_ACCOUNT_QUEST_STATE_H_
