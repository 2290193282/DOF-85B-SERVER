#ifndef OLDSRV_RAID_OPEN_SCHEDULE_POLICY_H_
#define OLDSRV_RAID_OPEN_SCHEDULE_POLICY_H_

#include <cstdint>
#include <string>
#include <vector>

namespace raid_open_schedule {

enum { kMaximumRanges = 32, kMaximumConfigBytes = 16384 };

struct TimeRange {
    TimeRange() : start_minute(0), end_minute(1440) {}
    TimeRange(uint16_t start, uint16_t end)
        : start_minute(start), end_minute(end) {}
    uint16_t start_minute;  // 0..1439; inclusive.
    uint16_t end_minute;    // 0..1440; exclusive. Below start crosses midnight.
};

struct Config {
    Config();  // Enabled, Monday..Sunday, 00:00-24:00.
    bool enabled;
    uint8_t weekdays_mask;  // Bit 0=Monday (1), bit 6=Sunday (7).
    std::vector<TimeRange> time_ranges;
};

// Pure parsing: newline-separated key=value, optional # comments and ASCII
// outer whitespace. Missing keys and an empty file retain defaults. Known
// keys are enabled (0/1), weekdays (unique 1..7), time_ranges (comma-separated
// HH:MM-HH:MM). Lists cannot be empty; 24:00 is allowed only as an end;
// equal endpoints are invalid. Ranges may overlap and form a union.
// Reject unknown/duplicate keys and inputs over the documented limits.
// On failure, *output remains unchanged. error is optional and cleared on
// success. This module never reads a clock/file or changes server state.
bool Parse(const std::string& text, Config* output, std::string* error = 0);

// weekday: Monday=1..Sunday=7, minute: 0..1439, second: 0..59.
// Time ranges have minute precision; second is validated but does not alter
// the half-open boundary. The after-midnight part belongs to its START day,
// including Sunday -> Monday. Invalid direct Config values fail closed.
bool IsOpenAt(const Config& config, int weekday, int minute, int second = 0);

// Exact value comparison, including range order (not semantic normalization).
bool SameConfig(const Config& left, const Config& right);

}  // namespace raid_open_schedule
#endif
