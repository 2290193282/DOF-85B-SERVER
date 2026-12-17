#include "old_game/economy/mall/inter_cn_devil_contract.h"

#include "old_data/db/event/db_cn_devil_contract.h"
#include "old_game/economy/mall/cn_devil_contract_runtime.h"

Inter_CnDevilContract::Inter_CnDevilContract() : ISigDispatcher() {}

Inter_CnDevilContract::~Inter_CnDevilContract() {}

int Inter_CnDevilContract::dispatch_sig(CUser* user,
                                        char* payload,
                                        int payload_size) {
    if (user && payload &&
        payload_size ==
            static_cast<int>(sizeof(cn_devil_contract_db::Message))) {
        const cn_devil_contract_db::Message response =
            *reinterpret_cast<const cn_devil_contract_db::Message*>(payload);
        (void)cn_devil_contract::ApplyDatabaseResult(user, response);
    }
    // An optional feature DB failure must not trigger Inter's fatal-disconnect
    // return contract.  The paid order remains auditable and retry-safe.
    return 0;
}
