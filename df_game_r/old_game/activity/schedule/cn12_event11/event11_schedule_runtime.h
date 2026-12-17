#ifndef CN12_EVENT11_SCHEDULE_RUNTIME_H
#define CN12_EVENT11_SCHEDULE_RUNTIME_H

#include <stdint.h>
#include <string>
#include <vector>

namespace cn12_event11 {
namespace runtime {

// Call exactly once from event_runtime_db_sync::SyncInitial's startup path,
// while DB_HANDLE_1 is exclusively owned by bootstrap. Concurrent/repeated
// calls never issue another query. A failed attempt stays closed until restart.
bool LoadOnceAtStartup();
bool IsLoaded();
bool IsScheduled(uint32_t event_index, int64_t utc_now);

struct ReadyDescriptor {
    uint32_t event_index;
    int32_t apply_type;
    std::string name;
    std::string explain;
};

// Pure descriptor composition: never sends a packet, starts a legacy event,
// invents readiness, or changes an existing descriptor. The caller supplies
// only independently approved mechanisms, with per-user readiness if needed.
// Event 116 is rejected: its existing native owner remains the sole publisher.
// An invalid ready batch or unavailable snapshot leaves output unchanged.
bool AppendReadyDescriptors(const std::vector<ReadyDescriptor>& approved_ready,
                            int64_t utc_now,
                            std::vector<ReadyDescriptor>* output);

#ifdef CN12_EVENT11_SCHEDULE_TESTING
// Test executable only; never compiled into the production adapter.
void ResetForTests();
#endif

}  // namespace runtime
}  // namespace cn12_event11
#endif
