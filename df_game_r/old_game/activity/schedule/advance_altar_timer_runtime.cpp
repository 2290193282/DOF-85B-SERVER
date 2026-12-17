#include "old_game/activity/schedule/advance_altar_stage_control_runtime.h"

#include "common/manager/game_manager.h"
#include "common/manager/global_lifecycle.h"
#include "infra/concurrent/timer/timer_queue.h"
#include "old_game/player/core/cuser.h"

#include <climits>
#include <map>
#include <utility>

namespace advancealtar {
namespace {

struct StageTimerTicket {
    StageControl* stage;
    CUser* owner;
    int charac_no;
    int unique_id;
    unsigned int nonce;
    StageEndType::T end_type;
};
typedef std::pair<int, int> StageTimerKey;
typedef std::map<StageTimerKey, StageTimerTicket> StageTimerTable;

StageTimerTable& StageTimers() {
    static StageTimerTable tickets;
    return tickets;
}
Mutex& StageTimerMutex() {
    static Mutex mutex;
    return mutex;
}
unsigned int& StageTimerNonce() {
    static unsigned int nonce = 0;
    return nonce;
}

int RegisterStageTimer(int index, int message, int delay,
                        StageEndType::T end_type) {
    CGameManager* const manager = G_CGameManager();
    StageControl* const stage = manager ? manager->getAdvanceAltar(index) : 0;
    CUser* const owner = stage ? stage->charac_data.getUser() : 0;
    if (index < 0 || index >= 600 || !owner || stage->getIndex() != index)
        return -1;
    MutexGuard guard(&StageTimerMutex());
    // Tickets never wrap into an earlier callback's identity.  This table
    // has at most four entries per pool slot and no object-layout changes.
    if (StageTimerNonce() >= static_cast<unsigned int>(INT_MAX)) return -1;
    StageTimerTicket ticket = {stage, owner, owner->getCurCharacNo(),
                              owner->get_unique_id(), ++StageTimerNonce(), end_type};
    const StageTimerKey key(index, message);
    StageTimers()[key] = ticket;
    const int result = G_TimerQueue()->InsertTimerInMilisecond(
        8, index, message, delay, message, static_cast<int>(ticket.nonce));
    if (result != 0) StageTimers().erase(key);
    return result;
}

}  // namespace

void Timer_StageControl::InvalidateTimers(int stage_index) {
    MutexGuard guard(&StageTimerMutex());
    for (int message = 167; message <= 170; ++message)
        StageTimers().erase(StageTimerKey(stage_index, message));
}

// IDA_EA: 0x863D112
// IDA_NAME: _ZN12advancealtar14Timer_MainTickC2Ev
Timer_MainTick::Timer_MainTick() : TimerSig() {}

// IDA_EA: 0x813DBE4 / 0x813DC14
// IDA_NAME: _ZN12advancealtar14Timer_MainTickD2Ev / _ZN12advancealtar14Timer_MainTickD0Ev
Timer_MainTick::~Timer_MainTick() {}

// IDA_EA: 0x812F798
// IDA_NAME: _ZN12advancealtar14Timer_MainTick12dispatch_sigEiij
// DEMANGLED: advancealtar::Timer_MainTick::dispatch_sig(int,int,unsigned int)
int Timer_MainTick::dispatch_sig(int, int, unsigned int) {
    G_CGameManager()->onTimeAdvanceAltar();
    RegistNextTimerGage();
    return 1;
}

// IDA_EA: 0x812F7B8
// IDA_NAME: _ZN12advancealtar14Timer_MainTick19RegistNextTimerGageEv
// DEMANGLED: advancealtar::Timer_MainTick::RegistNextTimerGage(void)
int Timer_MainTick::RegistNextTimerGage() {
    return G_TimerQueue()->InsertTimerInMilisecond(8, 0, 166, 1000, 0, 0);
}

// IDA_EA: 0x863D12E
// IDA_NAME: _ZN12advancealtar18Timer_StageControlC2Ev
Timer_StageControl::Timer_StageControl() : TimerSig() {}

// IDA_EA: 0x813DB96 / 0x813DBC6
// IDA_NAME: _ZN12advancealtar18Timer_StageControlD2Ev / _ZN12advancealtar18Timer_StageControlD0Ev
Timer_StageControl::~Timer_StageControl() {}

// IDA_EA: 0x812F806
// IDA_NAME: _ZN12advancealtar18Timer_StageControl12dispatch_sigEiij
// DEMANGLED: advancealtar::Timer_StageControl::dispatch_sig(int,int,unsigned int)
int Timer_StageControl::dispatch_sig(int stage_index,
                                     int timer_message,
                                     unsigned int nonce) {
    StageTimerTicket ticket;
    {
        MutexGuard guard(&StageTimerMutex());
        StageTimerTable::iterator found =
            StageTimers().find(StageTimerKey(stage_index, timer_message));
        if (found == StageTimers().end() || found->second.nonce != nonce)
            return 0;
        ticket = found->second;
        StageTimers().erase(found);
    }
    StageControl* const stage =
        G_CGameManager()->getAdvanceAltar(stage_index);
    if (!stage || stage != ticket.stage || stage->getIndex() != stage_index) {
        return 0;
    }
    CUser* const owner = stage->charac_data.getUser();
    if (!owner || owner != ticket.owner ||
        owner->getCurCharacNo() != ticket.charac_no ||
        owner->get_unique_id() != ticket.unique_id ||
        owner->getAdvanceAltarIndex() != stage_index ||
        owner->getAdvanceAltar() != stage) return 0;
    const int state = static_cast<int>(stage->getProcStage()->getState());
    if ((timer_message == 168 && state != 5) ||
        ((timer_message == 169 || timer_message == 170) && state != 6)) return 0;
    stage->onTimer(timer_message, ticket.end_type);
    return 1;
}

// IDA_EA: 0x812F850
// IDA_NAME: _ZN12advancealtar18Timer_StageControl21RegistTimerCheckFinshEi
// DEMANGLED: advancealtar::Timer_StageControl::RegistTimerCheckFinsh(int)
int Timer_StageControl::RegistTimerCheckFinsh(int stage_index) {
    return RegisterStageTimer(stage_index, 167, 5000, static_cast<StageEndType::T>(0));
}

// IDA_EA: 0x812F89C
// IDA_NAME: _ZN12advancealtar18Timer_StageControl22RegistTimerClearRewardEiNS_12StageEndType1TE
// DEMANGLED: advancealtar::Timer_StageControl::RegistTimerClearReward(int,advancealtar::StageEndType::T)
int Timer_StageControl::RegistTimerClearReward(int stage_index,
                                               StageEndType::T end_type) {
    return RegisterStageTimer(stage_index, 168, 3000, end_type);
}

// IDA_EA: 0x812F8EC
// IDA_NAME: _ZN12advancealtar18Timer_StageControl15RegistTimerEPLPEiNS_12StageEndType1TE
// DEMANGLED: advancealtar::Timer_StageControl::RegistTimerEPLP(int,advancealtar::StageEndType::T)
int Timer_StageControl::RegistTimerEPLP(int stage_index,
                                        StageEndType::T end_type) {
    return RegisterStageTimer(stage_index, 169, 1000, end_type);
}

// IDA_EA: 0x812F956
// IDA_NAME: _ZN12advancealtar18Timer_StageControl28RegistTimerEPLPReturnVillageEi
// DEMANGLED: advancealtar::Timer_StageControl::RegistTimerEPLPReturnVillage(int)
int Timer_StageControl::RegistTimerEPLPReturnVillage(int stage_index) {
    return RegisterStageTimer(stage_index, 170, 50000, static_cast<StageEndType::T>(0));
}

}  // namespace advancealtar
