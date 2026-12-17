#ifndef OLDSRV_DIMENSION_RESET_TICKET_INTER_H_
#define OLDSRV_DIMENSION_RESET_TICKET_INTER_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"

class InterDimensionResetTicket : public TaiwanInterfaceInterDispatcher {
public:
    InterDimensionResetTicket();
    virtual ~InterDimensionResetTicket();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#endif  // OLDSRV_DIMENSION_RESET_TICKET_INTER_H_
