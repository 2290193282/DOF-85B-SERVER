#ifndef OLDSRV_OLD_DATA_DB_EVENT_DB_LUCKY_CHARACTER_H_
#define OLDSRV_OLD_DATA_DB_EVENT_DB_LUCKY_CHARACTER_H_

#include <stdint.h>

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_data/db/event/lucky_character_db_contract.h"

class Stream;

namespace lucky_character_db {

class DBLuckyCharacter : public TaiwanInterfaceDBDispatcher {
public:
    DBLuckyCharacter();
    virtual ~DBLuckyCharacter();
    virtual int dispatch(int signal, int user_idx, Stream* stream);

    // Queues one bounded, process-global SELECT through the existing DB_Q
    // worker/handle 1.  No SQL is run from a packet or game timer thread.
    static bool QueueSnapshot(int server_group, uint64_t now_epoch,
                              uint32_t token);
};

#if defined(__i386__)
static_assert(sizeof(DBLuckyCharacter) == 0x08u,
              "lucky character Taiwan DB owner ABI drift");
#endif

}  // namespace lucky_character_db

#endif  // OLDSRV_OLD_DATA_DB_EVENT_DB_LUCKY_CHARACTER_H_
