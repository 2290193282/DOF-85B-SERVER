#ifndef OLDSRV_DB_CARRIER_ENTRY_QUOTA_H_
#define OLDSRV_DB_CARRIER_ENTRY_QUOTA_H_
#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"
#include <stdint.h>

namespace carrier_entry_quota {
enum { kDbSignal = 817, kMagic = 0x43514531, kVersion = 2, kRowCount = 5 };
enum Operation { kLoad = 1, kCharge = 2 };
enum Result { kRequest = 0, kSuccess = 1, kDatabaseFailure = 2, kRejected = 3 };
struct Row { uint32_t dungeon_index, maximum, used; };
// Exactly one bounded pointer-free DB_Q/ACK contract. 817 was unregistered
// in both restored tables; it is not a client packet or a queue-6 route.
// A versioned C++ type also changes Queue's link symbol: an old 112-byte
// caller cannot link to the new 124-byte queue writer. Zero rows are unused.
struct MessageV2 {
    uint32_t magic, version, operation, result;
    uint32_t account_id, charac_no, session_id, generation, serial;
    int32_t server_group;
    uint32_t epoch, dungeon_index, token[4];
    Row rows[kRowCount];
};
typedef MessageV2 Message;
static_assert(sizeof(Row) == 12u, "carrier row ABI");
static_assert(sizeof(Message) == 124u, "daily entry DB_Q/ACK v2 ABI");
uint32_t CurrentEpoch();
bool Queue(int user_idx, const Message& message);
class Database : public DBDispatcher {
public:
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
};
class Reply : public ISigDispatcher {
public:
    virtual int dispatch_sig(CUser* user, char* payload, int bytes);
};
}
#endif
