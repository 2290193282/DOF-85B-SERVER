#ifndef OLDSRV_OLD_DATA_DB_DUNGEON_DB_TOD_DAILY_CLEAR_H_
#define OLDSRV_OLD_DATA_DB_DUNGEON_DB_TOD_DAILY_CLEAR_H_

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_data/db/dungeon/tod_daily_clear_contract.h"

class Stream;

namespace tod_daily_clear {

// Uses the existing native DB_Q and exact group-specific DB2 handle. This is
// not a new socket or thread and never modifies the fixed TOD_UserState ABI.
class Database : public TaiwanInterfaceDBDispatcher {
public:
    Database();
    virtual ~Database();
    virtual int dispatch(int signal, int user_idx, Stream* stream);
};

// Server-local reset boundary derived from configured fatigue_time. Zero is
// an invalid/unavailable clock configuration. The DB worker recomputes it and
// rejects stale requests, including a request spanning the daily boundary.
uint32_t CurrentEpoch();
uint32_t EpochForTime(uint32_t server_clear_time);
bool QueueRequest(const Message& request);

#if defined(__i386__)
static_assert(sizeof(Database) == 0x08u, "TOD Taiwan DB dispatcher ABI drift");
#endif

}  // namespace tod_daily_clear

#endif  // OLDSRV_OLD_DATA_DB_DUNGEON_DB_TOD_DAILY_CLEAR_H_
