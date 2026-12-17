#include "infra/concurrent/timer/timer_create_dnf_db_load.h"

#include "common/manager/global_data.h"
#include "old_data/db/event/db_select_create_dnf_event_info.h"
#include "old_game/activity/reward/event_manager_abi.h"
#include "old_game/activity/schedule/event_value_types.h"
#include "old_game/dungeon/raid/raid_start_coordinator.h"

Timer_CreateDnfDbLoad::Timer_CreateDnfDbLoad() : TimerSig() {}

Timer_CreateDnfDbLoad::~Timer_CreateDnfDbLoad() {}

int Timer_CreateDnfDbLoad::dispatch_sig(int object_id,
                                        int param1,
                                        unsigned int param2) {
    if (object_id > 0 && param1 > 0 &&
        param2 ==
            static_cast<unsigned int>(raid::kRaidStartTimerSignature)) {
        return raid::CompleteScheduledRaidStart(
            object_id, static_cast<uint32_t>(param1));
    }

    // Official 0828 slot-174 behavior.  CEventCreateDnf queues this callback
    // with object_id/param1/param2 all zero; do not let an unrelated or stale
    // non-Raid payload suppress the periodic DB reload.
    CEventManager* const manager = GlobalData::s_event_manager;
    CEventBase* const event = manager ? manager->GetRepeatEvent(160) : 0;
    if (event && event->IsEventing(0)) {
        static_cast<CEventCreateDnf*>(event)->RegistNextTimer();
    }
    DBSelectCreateDnfEventInfo::makeRequest();
    return 1;
}
