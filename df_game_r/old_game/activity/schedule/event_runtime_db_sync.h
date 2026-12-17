#ifndef OLDSRV_OLD_GAME_ACTIVITY_EVENT_RUNTIME_DB_SYNC_H_
#define OLDSRV_OLD_GAME_ACTIVITY_EVENT_RUNTIME_DB_SYNC_H_

namespace event_runtime_db_sync {

// Load the authoritative activity window snapshot from dnf_event_info during
// startup.  A database query/fetch failure is a startup failure; invalid or
// externally handled individual rows are deferred without rejecting the
// process.
bool SyncInitial();

// Timer_DailySchedule minute-slot callback.  Pure in-memory evaluation of the
// snapshot published by SyncInitial: opens native activities whose Beijing
// date window has begun and closes those whose window has ended, then
// broadcasts once on any change.  Never queries the database; table edits
// require a restart, window edges do not.
void OnMinuteTick();

}  // namespace event_runtime_db_sync

#endif  // OLDSRV_OLD_GAME_ACTIVITY_EVENT_RUNTIME_DB_SYNC_H_
