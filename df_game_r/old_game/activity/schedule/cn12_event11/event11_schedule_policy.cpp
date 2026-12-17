#include "event11_schedule_policy.h"

namespace cn12_event11 {
bool IsKnownEvent(uint32_t id) {
    switch (id) {
    case 116: case 10028: case 363: case 364: case 366: case 367:
    case 380: case 425: case 433: case 457: case 458: return true;
    default: return false;
    }
}

bool ScheduleSnapshot::Load(const std::vector<ScheduleRow>& rows, bool complete) {
    loaded_ = false;
    rows_.clear();
    if (!complete || rows.size() > 11) return false;
    std::map<uint32_t, ScheduleRow> candidate;
    for (std::vector<ScheduleRow>::const_iterator it=rows.begin(); it!=rows.end(); ++it) {
        if (!IsKnownEvent(it->event_index) || it->enabled > 1 ||
            it->start < 0 || it->end < it->start ||
            // The legacy game's time_t is signed i386. Never silently wrap.
            it->end > 2147483647LL ||
            !candidate.insert(std::make_pair(it->event_index,*it)).second)
            return false;
    }
    rows_.swap(candidate);
    loaded_ = true;
    return true;
}

bool ScheduleSnapshot::IsScheduled(uint32_t id, int64_t now) const {
    if (!loaded_ || now < 0) return false;
    std::map<uint32_t,ScheduleRow>::const_iterator it=rows_.find(id);
    return it!=rows_.end() && it->second.enabled==1 &&
           now>=it->second.start && now<=it->second.end;
}

bool ScheduleSnapshot::CanActivate(uint32_t id,int64_t now,bool ready) const {
    return ready && IsScheduled(id,now);
}
}
