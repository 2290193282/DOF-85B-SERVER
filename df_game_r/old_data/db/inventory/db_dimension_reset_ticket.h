#ifndef OLDSRV_DB_DIMENSION_RESET_TICKET_H_
#define OLDSRV_DB_DIMENSION_RESET_TICKET_H_

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_data/db/inventory/dimension_reset_ticket_db_contract.h"

class Stream;

namespace dimension_reset_ticket_db {

bool Queue(const Request& request);

class Database : public TaiwanInterfaceDBDispatcher {
public:
    Database();
    virtual ~Database();
    virtual int dispatch(int signal, int user_idx, Stream* stream);
};

}  // namespace dimension_reset_ticket_db

#endif  // OLDSRV_DB_DIMENSION_RESET_TICKET_H_
