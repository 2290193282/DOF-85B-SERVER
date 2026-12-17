#ifndef OLDSRV_OLD_DATA_DB_INVENTORY_DB_UPDATE_AVATAR_INVENTORY_EXPANSION_SLOT_COUNT_H_
#define OLDSRV_OLD_DATA_DB_INVENTORY_DB_UPDATE_AVATAR_INVENTORY_EXPANSION_SLOT_COUNT_H_

#include "old_data/db/core/db_conn_info.h"
#include "old_data/db/core/db_dispatcher.h"

namespace avatar_inventory_expansion_db {

enum {
    // First DNF12 extension slot after the restored 0..851 DBTask table.
    kDbSignal = 852,
};

}  // namespace avatar_inventory_expansion_db

class DB_UpdateAvatarInventoryExpansionSlotCount : public DBDispatcher {
public:
    DB_UpdateAvatarInventoryExpansionSlotCount();
    virtual ~DB_UpdateAvatarInventoryExpansionSlotCount();

    virtual bool dispatch(int signal, int user_idx, Stream* stream);

    // True means the validated update was accepted by DB_Q.  Callers must not
    // publish runtime state or a success packet when this boundary fails.
    static bool QueueRequest(ENUM_SERVER_GROUP server_group,
                             int user_idx,
                             unsigned int charac_no,
                             int expected_expansion_slot_count,
                             int target_expansion_slot_count);
};

#endif  // OLDSRV_OLD_DATA_DB_INVENTORY_DB_UPDATE_AVATAR_INVENTORY_EXPANSION_SLOT_COUNT_H_
