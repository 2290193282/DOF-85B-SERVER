#ifndef OLDSRV_DB_DB_UPGRADE_ACCOUNT_CARGO_H_
#define OLDSRV_DB_DB_UPGRADE_ACCOUNT_CARGO_H_

#include "old_data/db/core/db_dispatcher.h"

struct SIG_UPGRADE_ACCOUNT_CARGO_RESULT;

// IDA_EA: 0x843AF76/0x843B15E/0x844F3EA/0x845C7BA/0x845C7EA.
// IDA unit: 02_login_account/DB_UpgradeAccountCargo.
class DB_UpgradeAccountCargo : public DBDispatcher {
public:
    DB_UpgradeAccountCargo();
    virtual ~DB_UpgradeAccountCargo();

    virtual bool dispatch(int signal, int user_idx, Stream* stream);
    static bool makeRequest(int user_idx,
                            unsigned int account_id,
                            int expected_capacity,
                            int target_capacity,
                            int cost_item_id,
                            int cost_item_count,
                            int cost_item_before,
                            int cost_item_slot,
                            int cost_gold,
                            int money_before,
                            unsigned int charac_no,
                            bool silent = false);
    static void makeTransitionRequest(int user_idx,
                                      const SIG_UPGRADE_ACCOUNT_CARGO_RESULT& state,
                                      unsigned char mode,
                                      bool silent);
};

#endif  // OLDSRV_DB_DB_UPGRADE_ACCOUNT_CARGO_H_
