#ifndef OLDSRV_DB_RAID_PHASE_REWARD_H_
#define OLDSRV_DB_RAID_PHASE_REWARD_H_

#include "old_data/db/core/taiwan_interface_db_dispatcher.h"
#include "old_game/dungeon/raid/raid_phase_reward_delivery.h"

namespace raid {
class DBRaidPhaseReward : public TaiwanInterfaceDBDispatcher {
public:
    DBRaidPhaseReward();
    virtual ~DBRaidPhaseReward();
    virtual int dispatch(int signal, int user_idx, Stream* stream);
};

class InterRaidPhaseReward : public TaiwanInterfaceInterDispatcher {
public:
    InterRaidPhaseReward();
    virtual ~InterRaidPhaseReward();
    virtual int dispatch_sig(CUser* user, char* payload, int payload_size);
};

#if defined(__i386__)
static_assert(sizeof(DBRaidPhaseReward) == 8u &&
              sizeof(InterRaidPhaseReward) == 8u,
              "Raid reward dispatchers preserve Taiwan interface ABI");
#endif
}  // namespace raid

#endif
