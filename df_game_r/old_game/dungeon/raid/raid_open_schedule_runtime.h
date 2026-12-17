#ifndef OLDSRV_RAID_OPEN_SCHEDULE_RUNTIME_H_
#define OLDSRV_RAID_OPEN_SCHEDULE_RUNTIME_H_

namespace raid_open_runtime {

enum { kClientEventId = 181 };

// One process-wide configuration, evaluated in the server's local timezone.
// Default/missing file: every day 00:00-24:00. First invalid configuration
// closes only this gate; later invalid reloads retain the last valid policy.
bool IsOpenNow();

// Called by the existing main-dispatch daily-schedule timer. Reloads the small
// config and broadcasts a full event108 snapshot only on open/closed change.
// Does not disconnect players, modify rewards, or abort an active raid.
void OnMinuteTick();
const char* ConfigurationPath();

}  // namespace raid_open_runtime
#endif
