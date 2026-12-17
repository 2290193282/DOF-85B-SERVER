#ifndef OLDSRV_CUBE_CONTRACT_RUNTIME_H_
#define OLDSRV_CUBE_CONTRACT_RUNTIME_H_

#include <stdint.h>

#include "infra/concurrent/timer/timer_sig.h"

class CUser;

namespace cube_contract {

enum { kTimerMessage = 154, kFirstDelayMs = 1000,
       kPeriodMs = 30000, kPremiumType = 97 };

// etc/premiumserviceeffect.etc type 97 [add selectAble equipment list]
// loader.  The CN12 client contract window prepends a "none" slot to that
// PVF list (client sub_C412D0 sends the zero-based window index as the wire
// type), so wire type T selects PVF entry T-1 and wire type 0 is "none",
// which is only meaningful with enabled=0.  LoadCatalog() falls back to the
// currently packed Script.pvf's known six materials when the parse fails.
void LoadCatalog();
int MaterialCount();
int MaterialForWireType(int wire_type);

// An accepted dungeon start invalidates any timer from the previous run
// before the next scene has finished loading.
void OnRunStarting(CUser* user, uint64_t run_token);

// The caller must have queued NOTI30 FINISH_LOADING and activated the first
// room.  A party's original IsFirstEnterDungeon flag determines whether this
// is a new run; the token independently prevents duplicate callbacks.
void OnFirstMapReady(CUser* user, uint64_t run_token);

// Called only after CMD536 selection validation and state mutation.  A
// duplicate selection does not restart the thirty-second cadence.
void OnSelectionChanged(CUser* user, bool enabled, uint8_t type);

class Timer_CubeContractTick : public TimerSig {
public:
    Timer_CubeContractTick();
    virtual ~Timer_CubeContractTick();
    virtual int dispatch_sig(int user_uid, int unique_id,
                             unsigned int generation);
};

}  // namespace cube_contract

#endif  // OLDSRV_CUBE_CONTRACT_RUNTIME_H_
