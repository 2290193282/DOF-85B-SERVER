#ifndef OLDSRV_OLD_GAME_PVP_BATTLEFIELD_TIMER_POWER_WAR_RUNTIME_H_
#define OLDSRV_OLD_GAME_PVP_BATTLEFIELD_TIMER_POWER_WAR_RUNTIME_H_

#include "infra/concurrent/timer/timer_sig.h"

#include <vector>

class CUser;

namespace power_war_runtime {

enum TimerMessage {
    kRefreshProcessInfoTimerMessage = 123,
    kGeneratePowerUpTimerMessage = 124,
    kNotifyPowerUpTimeTimerMessage = 125,
    kCheckAbuserTimerMessage = 128,
};

// Completes the packet-visible portion of the official CPowerWarEvent start
// transaction.  The caller must already own the event flag; on false it must
// roll that flag back so queued callbacks observe an inactive event.
bool StartEventRuntime();

}  // namespace power_war_runtime

// IDA_EA: 0x863CC3E / 0x86382D8 / 0x8638316
class TimerRefreshPowerWarProcessInfo : public TimerSig {
public:
    virtual int dispatch_sig(int object_id,
                             int param1,
                             unsigned int param2);
    static bool RegisterNextTimer(int delay_seconds);
};

// IDA_EA: 0x863CC5A / 0x8638560 / 0x8638960 / 0x8638AAC / 0x8638B5C
class TimerGeneratePowerUp : public TimerSig {
public:
    virtual int dispatch_sig(int object_id,
                             int param1,
                             unsigned int param2);
    static bool RegisterNextTimer(int delay_seconds);

private:
    static void GeneratePowerUp(std::vector<CUser*>& candidates,
                                int requested_count);
    static bool SendPowerUpInfo(int power_a_count, int power_b_count);
    std::vector<CUser*> power_a_candidates_;
    std::vector<CUser*> power_b_candidates_;
};

// IDA_EA: 0x863BC12 / 0x863835A / 0x863847E / 0x86384C2
class TimerGeneratePowerUpNotiTime : public TimerSig {
public:
    virtual int dispatch_sig(int object_id,
                             int param1,
                             unsigned int param2);
    static bool RegisterNextTimer(int delay_seconds);

private:
    static bool SendNotificationTime(int remaining_time);
};

// IDA_EA: 0x863CCCE / 0x863825C / 0x8638294
class TimerCheckPowerWarAbuser : public TimerSig {
public:
    virtual int dispatch_sig(int object_id,
                             int param1,
                             unsigned int param2);

private:
    static bool RegisterNextTimer(int delay_seconds);
};

#if defined(__SIZEOF_POINTER__) && __SIZEOF_POINTER__ == 4
static_assert(sizeof(TimerRefreshPowerWarProcessInfo) == 0x04u,
              "PowerWar refresh timer ABI must stay vptr-only");
static_assert(sizeof(TimerGeneratePowerUp) == 0x1cu,
              "PowerWar generation timer must retain two vector members");
static_assert(sizeof(TimerGeneratePowerUpNotiTime) == 0x04u,
              "PowerWar countdown timer ABI must stay vptr-only");
static_assert(sizeof(TimerCheckPowerWarAbuser) == 0x04u,
              "PowerWar abuse timer ABI must stay vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_PVP_BATTLEFIELD_TIMER_POWER_WAR_RUNTIME_H_
