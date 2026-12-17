#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/player/core/cuser.h"

#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"

// IDA_EA: 0x866AF1C
// IDA_NAME: _ZN5CUser10CheckMoneyEi
// DEMANGLED: CUser::CheckMoney(int)


bool CUser::CheckMoney(int money) {
  return getCurCharacMoney() + money <=
         carry_gold::LimitForUser(
             this, G_CDataManager()->GetMoneyLimitPerLevel(get_charac_level(), get_acc_name()));
}


