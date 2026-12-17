#ifndef OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_SCHEDULE_H_
#define OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_SCHEDULE_H_

#include <stdint.h>

#include <vector>

#include "old_data/PVF/event/minority_event_script.h"
#include "old_data/db/event/minority_event_db_contract.h"

namespace activity {
namespace minority {

struct MinorityEventScheduleEntry {
    MinorityEventScheduleEntry();

    uint64_t schedule_id;
    uint64_t prepare_at;
    uint64_t voting_at;
    uint64_t result_at;
    int32_t server_group;
    uint32_t random_seed;
    uint8_t event_round;
    uint8_t reserved[3];
};

// Format: one whitespace-separated record per line:
// schedule_id server_group event_round random_seed prepare_at voting_at result_at
// Blank lines and lines whose first non-space character is '#' are ignored.
// Parsing is transactional and rejects duplicates, trailing fields and
// non-monotonic schedules.
bool LoadMinorityEventSchedule(
    const char* filename,
    std::vector<MinorityEventScheduleEntry>* output);

// Chooses the newest configured schedule whose PREPARE time has begun.  A
// future-only or missing schedule fails closed.
bool SelectMinorityEventSchedule(
    const std::vector<MinorityEventScheduleEntry>& schedules,
    int32_t server_group,
    uint64_t now,
    MinorityEventScheduleEntry* output);

// Uses the target PVF importer output and the official five-by-three client
// geometry to build an immutable DB publication request.
bool BuildMinorityEventScheduleControl(
    const pvf::minority::MinorityEventScript& script,
    const MinorityEventScheduleEntry& schedule,
    minority_event_db::ScheduleControlRequest* output);

}  // namespace minority
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_SCHEDULE_H_
