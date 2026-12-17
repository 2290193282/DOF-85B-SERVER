#ifndef OLDSRV_TOWN_STAMINA_RECOVERY_H_
#define OLDSRV_TOWN_STAMINA_RECOVERY_H_

namespace town_stamina_recovery {
// Dispatch-thread, existing global 60-second schedule. No per-character
// timers survive a character switch; only current entered town users qualify.
void OnMinuteTick();
}  // namespace town_stamina_recovery

#endif
