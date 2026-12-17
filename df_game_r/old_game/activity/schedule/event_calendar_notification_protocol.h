#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_CALENDAR_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_CALENDAR_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace event_calendar_notification_protocol {

enum { kMaximumEventCalendarRecords = 255 };

struct EventHistoryInfoEntry {
    uint16_t event_id;
    int32_t history_value;
};

// EVENT_INIT_INFO has polymorphic per-event tails.  The caller writes those
// tails only into scratch; destination is committed after the count is
// backfilled and finalization succeeds.
bool BeginEventInitInfoNotification(PacketGuard& scratch,
                                    int32_t today_time,
                                    int* count_index);
bool CommitEventInitInfoNotification(PacketGuard& destination,
                                     PacketGuard& scratch,
                                     int count_index,
                                     uint8_t event_count);

bool BuildEventHistoryInfoNotification(
    PacketGuard& destination,
    const EventHistoryInfoEntry* entries,
    size_t entry_count);

}  // namespace event_calendar_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_EVENT_CALENDAR_NOTIFICATION_PROTOCOL_H_
