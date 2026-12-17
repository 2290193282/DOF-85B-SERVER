#ifndef OLDSRV_DB_LOST_LAND_ENTRY_H_
#define OLDSRV_DB_LOST_LAND_ENTRY_H_

#include "old_data/db/core/db_dispatcher.h"
#include "old_data/db/legacy_dispatch/sig_dispatcher.h"

#include <stdint.h>

namespace lost_land_entry {

enum {
    // 821 is the avatar durable-mutation barrier. 801 is verified free in
    // both DB_Q and Inter plus their special-control/sender paths. Keep the
    // request and reply on this one shared constant for full-source builds.
    kDbSignal = 801,
    kMagic = 0x4c4c4531,  // LLE1
    kVersion = 1
};

enum Operation {
    kLoad = 1,
    kEarnBonus = 2,
    kCharge = 3
};

enum Result {
    kRequest = 0,
    kSuccess = 1,
    kDatabaseFailure = 2,
    kRejected = 3
};

struct Message {
    uint32_t magic;
    uint32_t version;
    uint32_t operation;
    uint32_t result;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t session_id;
    uint32_t generation;
    uint32_t serial;
    int32_t server_group;
    uint32_t day_epoch;
    uint32_t dungeon_index;
    uint32_t used_fatigue;
    uint32_t token[4];
    uint8_t free_used;
    uint8_t bonus_earned;
    uint8_t bonus_used;
    uint8_t reserved_47;
};

static_assert(sizeof(Message) == 72u, "lost-land DB_Q/ACK ABI");

uint32_t CurrentDayEpoch();
bool Queue(int user_idx, const Message& message);

class Database : public DBDispatcher {
public:
    virtual bool dispatch(int signal, int user_idx, Stream* stream);
};

class Reply : public ISigDispatcher {
public:
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

}  // namespace lost_land_entry

#endif  // OLDSRV_DB_LOST_LAND_ENTRY_H_
