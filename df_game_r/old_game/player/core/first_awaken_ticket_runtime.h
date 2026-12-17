#ifndef OLDSRV_FIRST_AWAKEN_TICKET_RUNTIME_H_
#define OLDSRV_FIRST_AWAKEN_TICKET_RUNTIME_H_

class CUser;
class CStackableItem;

namespace first_awaken_ticket {

// CMD516 action116 owner. Use consumes the coupon itself after all checks;
// its caller must not run the generic action/consumption path afterwards.
int Use(CUser* user, int slot, int item_space, CStackableItem* item);
void Synchronize(CUser* user, int slot, int item_space);

}  // namespace first_awaken_ticket

#endif
