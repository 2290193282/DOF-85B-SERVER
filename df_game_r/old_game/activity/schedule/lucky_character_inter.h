#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_LUCKY_CHARACTER_INTER_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_LUCKY_CHARACTER_INTER_H_

#include "common/manager/taiwan_interface_inter_dispatcher.h"

class CUser;

// Taiwan inner route 38 is process-global.  The outer DISPATCH_Q envelope
// deliberately carries UID -1, so the CUser* argument may be null.
class InterLuckyCharacterSchedule : public TaiwanInterfaceInterDispatcher {
public:
    InterLuckyCharacterSchedule();
    virtual ~InterLuckyCharacterSchedule();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(InterLuckyCharacterSchedule) == 0x08u,
              "lucky schedule Taiwan Inter owner ABI drift");
#endif

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_LUCKY_CHARACTER_INTER_H_
