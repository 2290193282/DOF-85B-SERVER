#ifndef CN12_EVENT11_SCHEDULE_POLICY_H
#define CN12_EVENT11_SCHEDULE_POLICY_H

#include <stdint.h>
#include <map>
#include <vector>

// Candidate policy only: not linked into a live server or client. Read UTC
// seconds with MySQL TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',start_time).
// Never feed these client indices into the legacy repeat_events_[166] array.
namespace cn12_event11 {
struct ScheduleRow {
    uint32_t event_index;
    uint32_t enabled;
    int64_t start;
    int64_t end;  // Inclusive UTC seconds.
};

bool IsKnownEvent(uint32_t event_index);

class ScheduleSnapshot {
public:
    ScheduleSnapshot() : loaded_(false), rows_() {}
    // Failed or incomplete loads close this snapshot. An empty complete result
    // closes every activity. Duplicate/unknown/invalid rows reject the batch.
    bool Load(const std::vector<ScheduleRow>& rows, bool complete);
    bool IsScheduled(uint32_t event_index, int64_t now) const;
    // Time configuration alone is never proof that the game mechanism works.
    bool CanActivate(uint32_t event_index, int64_t now,
                     bool verified_handler_ready) const;
    bool loaded() const { return loaded_; }
private:
    bool loaded_;
    std::map<uint32_t, ScheduleRow> rows_;
};
}
#endif
