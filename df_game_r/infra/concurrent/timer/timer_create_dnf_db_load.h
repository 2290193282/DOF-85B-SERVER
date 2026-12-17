#ifndef OLDSRV_INFRA_CONCURRENT_TIMER_TIMER_CREATE_DNF_DB_LOAD_H_
#define OLDSRV_INFRA_CONCURRENT_TIMER_TIMER_CREATE_DNF_DB_LOAD_H_

#include "infra/concurrent/timer/timer_sig.h"

// Official TimerDispatcher slot-174 owner.  The zero-argument CreateDnf DB
// refresh path remains byte-for-byte in its recovered role; DNF12 Raid uses
// the otherwise unused object-id/param fields only when its explicit timer
// signature is present.
class Timer_CreateDnfDbLoad : public TimerSig {
public:
    // IDA_EA: 0x863D182
    // IDA_NAME: _ZN21Timer_CreateDnfDbLoadC2Ev
    Timer_CreateDnfDbLoad();

    // IDA_EA: 0x863E3A0 / 0x863E3D0
    // IDA_NAME: _ZN21Timer_CreateDnfDbLoadD2Ev / D0Ev
    virtual ~Timer_CreateDnfDbLoad();

    // IDA_EA: 0x863BA46
    // IDA_NAME: _ZN21Timer_CreateDnfDbLoad12dispatch_sigEiij
    virtual int dispatch_sig(int object_id,
                             int param1,
                             unsigned int param2);
};

#if defined(__i386__)
static_assert(sizeof(Timer_CreateDnfDbLoad) == 0x04u,
              "Timer_CreateDnfDbLoad must retain its vptr-only i386 ABI");
#endif

#endif  // OLDSRV_INFRA_CONCURRENT_TIMER_TIMER_CREATE_DNF_DB_LOAD_H_
