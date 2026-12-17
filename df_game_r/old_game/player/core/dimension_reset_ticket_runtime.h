#ifndef OLDSRV_DIMENSION_RESET_TICKET_RUNTIME_H_
#define OLDSRV_DIMENSION_RESET_TICKET_RUNTIME_H_

#include <stdint.h>

#include "old_data/db/inventory/dimension_reset_ticket_db_contract.h"

class CUser;
class CStackableItem;

namespace dimension_reset_ticket {

// Only the two PVF Otherverse reset vouchers are owned here.  Zero means the
// CMD516 reply will be delivered asynchronously; otherwise caller sends the
// normal immediate error reply.
int Begin(CUser* user, int slot, uint8_t item_space,
          CStackableItem* item);
bool LoadState(CUser* user);
void OnDatabaseResult(CUser* user,
                      const dimension_reset_ticket_db::Result& result);

}  // namespace dimension_reset_ticket

#endif  // OLDSRV_DIMENSION_RESET_TICKET_RUNTIME_H_
