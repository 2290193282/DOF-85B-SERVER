#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_TIMER_SCHEDULE_GUILD_WAR_END_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_TIMER_SCHEDULE_GUILD_WAR_END_H_

#include "infra/concurrent/timer/timer_sig.h"

// Official 0828 TimerDispatcher slot 98 callback.  The object carries no
// state; the queued phase value owns the guild-war shutdown countdown.
class TimerScheduleGuildWarEnd : public TimerSig {
public:
    // IDA_EA: 0x86331D0
    // IDA_NAME: _ZN24TimerScheduleGuildWarEnd12dispatch_sigEiij
    // DEMANGLED: TimerScheduleGuildWarEnd::dispatch_sig(int,int,unsigned int)
    virtual int dispatch_sig(int object_id,
                             int param1,
                             unsigned int phase);

    // IDA_EA: 0x863C7A6 / 0x8640EA2 / 0x8640ED2
    TimerScheduleGuildWarEnd();
    virtual ~TimerScheduleGuildWarEnd();
};

#if defined(__i386__)
static_assert(sizeof(TimerScheduleGuildWarEnd) == 0x04u,
              "TimerScheduleGuildWarEnd must remain TimerSig-only on i386");
#endif

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_TIMER_SCHEDULE_GUILD_WAR_END_H_
