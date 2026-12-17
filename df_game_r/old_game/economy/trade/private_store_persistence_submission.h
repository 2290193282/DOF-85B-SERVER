#ifndef OLDSRV_PRIVATE_STORE_PERSISTENCE_SUBMISSION_H_
#define OLDSRV_PRIVATE_STORE_PERSISTENCE_SUBMISSION_H_

#include <stdint.h>

#include "old_data/db/core/db_runtime_payloads.h"
#include "old_data/db/core/db_conn_info.h"
#include "old_game/economy/inventory/inventory.h"

class CUser;

namespace private_store {

// Owns all queue streams needed by one private-store state transition.  The
// streams are completely built before live inventory changes and submitted as
// one queue operation when both a store save and seller mail are required.
// A single prepared stream is also accepted for the legacy BuyItem/SellItem
// ABI wrappers, while preserving the same checked queue-ownership handoff.
class PrivateStorePersistenceBatch {
public:
    PrivateStorePersistenceBatch();
    ~PrivateStorePersistenceBatch();

    bool PrepareStoreSave(CUser* seller,
                          const PrivateStoreItem* items,
                          unsigned int item_count,
                          bool use_doll);
    bool PrepareMoneyMail(const char* title,
                          const Inven_Item& item,
                          unsigned int money,
                          unsigned int receiver_charac_no,
                          const char* text,
                          int text_length,
                          ENUM_SERVER_GROUP server_group);
    bool PrepareItemMail(const char* title,
                         const Inven_Item* items,
                         unsigned int item_count,
                         unsigned int sender,
                         unsigned int receiver_charac_no,
                         const char* text,
                         int text_length,
                         unsigned int occurrence_days,
                         ENUM_SERVER_GROUP server_group,
                         bool unlimit);
    bool Submit();

private:
    PrivateStorePersistenceBatch(const PrivateStorePersistenceBatch&);
    PrivateStorePersistenceBatch& operator=(
        const PrivateStorePersistenceBatch&);

    struct Impl;
    Impl* impl_;
};

}  // namespace private_store

#endif  // OLDSRV_PRIVATE_STORE_PERSISTENCE_SUBMISSION_H_
