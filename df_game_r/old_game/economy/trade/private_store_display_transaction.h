#ifndef OLDSRV_PRIVATE_STORE_DISPLAY_TRANSACTION_H_
#define OLDSRV_PRIVATE_STORE_DISPLAY_TRANSACTION_H_

#include <stdint.h>

#include "old_data/db/core/db_runtime_payloads.h"

namespace private_store {

class CPrivateStore;

// Detached preview for CMD87.  Prepare performs every validation and builds
// the desired inventory/store image; Commit is the first live mutation.
class PrivateStoreDisplayTransaction {
public:
    PrivateStoreDisplayTransaction(CPrivateStore* store, uint16_t doll_slot);
    ~PrivateStoreDisplayTransaction();

    bool Prepare();
    bool CopyPreparedItems(PrivateStoreItem* destination,
                           unsigned int item_count) const;
    bool Commit();
    void Rollback();
    void Publish();

private:
    PrivateStoreDisplayTransaction(const PrivateStoreDisplayTransaction&);
    PrivateStoreDisplayTransaction& operator=(
        const PrivateStoreDisplayTransaction&);

    struct Impl;
    Impl* impl_;
};

}  // namespace private_store

#endif  // OLDSRV_PRIVATE_STORE_DISPLAY_TRANSACTION_H_
