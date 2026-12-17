#include "event11_runtime_bridge.h"
#include "old_game/player/core/cuser.h"

#include <cstring>

#include "common/manager/global_data.h"
#include "common/manager/gm_accounts_abi.h"
#include "old_game/player/core/cuser_global_info_handle.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/progression/quest/gm_web_job/job_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"

// IDA_EA: 0x8658910
// IDA_NAME: _ZN5CUser7log_outEv
// DEMANGLED: CUser::log_out(void)
CUser* CUser::log_out() {
    gm_web_job::ResetLiveSidecar(this);
    // Durable outbox rows are intentionally not finalized or deleted here.
    expert_job_giveup::ClearLiveSidecar(this);
    increase_chance_lottery::ClearLiveSidecar(this);
    raid_inventory_reward::ClearLiveSidecar(this);
    cn_rental::ClearLiveSidecar(this);
    cn12_event11_bridge::OnDisconnect(this);
    trade_count_ = 0;
    resetPlayExpAdd();
    set_multiboxLotteryItemFailCnt(0);

    const unsigned int account_id = static_cast<unsigned int>(get_acc_id());
    if (GlobalData::s_pGMAccounts_) {
        GlobalData::s_pGMAccounts_->removeGM(account_id, 3u);
    }

    history_stream_ = 0;
    state_ = 0;
    account_id_ = 0;

    CUserGlobalInfoHandleInstance()->reset_uniqueid_flag(
        static_cast<uint16_t>(get_unique_id()));
    set_unique_id(0);
    SetSlotIDX(0);
    SetIncreID(0);
    std::memset(account_name_, 0, sizeof(account_name_));
    connection_check_count_ = 0u;
    logout_state_byte_ = 0u;
    network_.disconnect();
    return reset();
}
