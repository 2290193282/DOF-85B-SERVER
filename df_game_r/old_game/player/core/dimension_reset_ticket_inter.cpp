#include "old_game/player/core/dimension_reset_ticket_inter.h"

#include <cstring>

#include "old_data/db/inventory/dimension_reset_ticket_db_contract.h"
#include "old_game/player/core/dimension_reset_ticket_runtime.h"

InterDimensionResetTicket::InterDimensionResetTicket()
    : TaiwanInterfaceInterDispatcher(static_cast<TaiwanInternalPack::T>(
          dimension_reset_ticket_db::kInnerCode)) {}
InterDimensionResetTicket::~InterDimensionResetTicket() {}

int InterDimensionResetTicket::dispatch_sig(CUser* user,
                                             char* payload,
                                             int payload_size) {
    if (!payload ||
        payload_size != static_cast<int>(
            sizeof(dimension_reset_ticket_db::Result))) {
        return 0;
    }
    dimension_reset_ticket_db::Result result = {};
    std::memcpy(&result, payload, sizeof(result));
    if (!dimension_reset_ticket_db::ValidResult(result)) return 0;
    dimension_reset_ticket::OnDatabaseResult(user, result);
    // InterDispatcher treats a nonzero callback result as a disconnect
    // reason. This is a handled reply, not the DB queue's boolean success.
    return 0;
}
