#ifndef OLDSRV_OLD_GAME_DUNGEON_TOWER_TOD_DAILY_CLEAR_RUNTIME_H_
#define OLDSRV_OLD_GAME_DUNGEON_TOWER_TOD_DAILY_CLEAR_RUNTIME_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"
#include "old_data/db/dungeon/tod_daily_clear_contract.h"

class CUser;

namespace tod_daily_clear {

// The DB2 sidecar is authoritative for successful clears. A character cannot
// enter while its snapshot or a preceding clear is awaiting DB confirmation.
void BeginSession(CUser* user);
void RefreshDay(CUser* user);
void ResetSession(CUser* user);
bool CanEnter(CUser* user);

// One accepted admission owns one successful-clear token. Preparing happens
// before any ticket deletion; AbortAdmission is only used if admission fails.
bool PrepareAdmission(CUser* user, unsigned int floor);
void AbortAdmission(CUser* user);
void CompleteAdmission(CUser* user);
bool BeginClear(CUser* user, unsigned int floor);
void CompleteClear(CUser* user, unsigned int floor, unsigned int clear_time);

void RetryPending();
void ApplyReply(const Message& reply);

class Reply : public TaiwanInterfaceInterDispatcher {
public:
    Reply();
    virtual ~Reply();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

}  // namespace tod_daily_clear

#if defined(__i386__)
static_assert(sizeof(tod_daily_clear::Reply) == 0x08u,
              "TOD Taiwan Inter owner ABI drift");
#endif

#endif  // OLDSRV_OLD_GAME_DUNGEON_TOWER_TOD_DAILY_CLEAR_RUNTIME_H_
