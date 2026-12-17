#ifndef OLDSRV_OLD_DATA_DB_QUEST_EXPERT_JOB_GIVEUP_OUTBOX_H_
#define OLDSRV_OLD_DATA_DB_QUEST_EXPERT_JOB_GIVEUP_OUTBOX_H_

#include "old_data/db/quest/expert_job_giveup_contract.h"
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/core/taiwan_interface_db_dispatcher.h"

class Stream;

namespace expert_job_giveup_db {

class DBExpertJobGiveupBarrier : public DBDispatcher {
public:
    DBExpertJobGiveupBarrier();
    virtual ~DBExpertJobGiveupBarrier();
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
};

class DBExpertJobGiveupOutbox : public TaiwanInterfaceDBDispatcher {
public:
    DBExpertJobGiveupOutbox();
    virtual ~DBExpertJobGiveupOutbox();
    virtual int dispatch(int signal, int user_idx, Stream* stream);

    static bool QueueApply(const ApplyRequest& request);
    static bool QueueSelectCharacterPreflight(
        const PreflightRequest& request);
    static bool QueueFinalize(const RequestHeader& applied_header);
};

// Called by the signal-820 select-character preflight.  Every state-0/1
// intent for this character is idempotently completed and exactly reread;
// state 2 is then strictly finalized to state 3 as the existing dual-DB
// post-image proof.  Only then may the original cache/DB decision continue.
bool RecoverPendingForCharacter(int server_group,
                                uint32_t account_id,
                                uint32_t charac_no);

}  // namespace expert_job_giveup_db

#endif  // OLDSRV_OLD_DATA_DB_QUEST_EXPERT_JOB_GIVEUP_OUTBOX_H_
