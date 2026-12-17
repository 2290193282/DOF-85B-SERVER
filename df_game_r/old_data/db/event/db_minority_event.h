#ifndef OLDSRV_OLD_DATA_DB_EVENT_DB_MINORITY_EVENT_H_
#define OLDSRV_OLD_DATA_DB_EVENT_DB_MINORITY_EVENT_H_

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_data/db/event/minority_event_db_contract.h"

class Stream;

namespace minority_event_db {

class DBMinorityEvent : public TaiwanInterfaceDBDispatcher {
public:
    DBMinorityEvent();
    virtual ~DBMinorityEvent();
    virtual int dispatch(int signal, int user_idx, Stream* stream);

    static bool QueueRequest(int user_idx, const Request& request);
    static bool QueueScheduleControl(
        const ScheduleControlRequest& request);
};

#if defined(__i386__)
static_assert(sizeof(DBMinorityEvent) == 0x08u,
              "minority event Taiwan DB owner must preserve base ABI");
#endif

}  // namespace minority_event_db

#endif  // OLDSRV_OLD_DATA_DB_EVENT_DB_MINORITY_EVENT_H_
