#include "old_game/dungeon/raid/raid_open_schedule_policy.h"

#include <sstream>

namespace raid_open_schedule {
namespace {

std::string Trim(const std::string& value) {
    const std::string whitespace(" \t\r\n\v\f");
    const std::string::size_type first = value.find_first_not_of(whitespace);
    if (first == std::string::npos) return std::string();
    const std::string::size_type last = value.find_last_not_of(whitespace);
    return value.substr(first, last - first + 1);
}

bool Fail(std::string* error, unsigned int line, const char* message) {
    if (error) {
        std::ostringstream text;
        if (line != 0) text << "line " << line << ": ";
        text << message;
        *error = text.str();
    }
    return false;
}

bool SplitList(const std::string& text, std::vector<std::string>* items) {
    if (!items) return false;
    items->clear();
    std::string::size_type start = 0;
    for (;;) {
        const std::string::size_type comma = text.find(',', start);
        const std::string item = Trim(text.substr(start,
            comma == std::string::npos ? std::string::npos : comma - start));
        if (item.empty()) return false;
        items->push_back(item);
        if (comma == std::string::npos) return true;
        start = comma + 1;
    }
}

bool ClockMinute(const std::string& text, bool allow_24, uint16_t* output) {
    if (!output || text.size() != 5 || text[2] != ':' ||
        text[0] < '0' || text[0] > '9' || text[1] < '0' || text[1] > '9' ||
        text[3] < '0' || text[3] > '9' || text[4] < '0' || text[4] > '9') {
        return false;
    }
    const unsigned int hour = (text[0] - '0') * 10u + (text[1] - '0');
    const unsigned int minute = (text[3] - '0') * 10u + (text[4] - '0');
    if (minute >= 60 || hour > 24 ||
        (hour == 24 && (!allow_24 || minute != 0))) return false;
    *output = static_cast<uint16_t>(hour * 60 + minute);
    return true;
}

bool ValidConfig(const Config& config) {
    if (config.weekdays_mask == 0 || (config.weekdays_mask & 0x80u) != 0 ||
        config.time_ranges.empty() || config.time_ranges.size() > kMaximumRanges) {
        return false;
    }
    for (std::size_t i = 0; i < config.time_ranges.size(); ++i) {
        const TimeRange& range = config.time_ranges[i];
        if (range.start_minute >= 1440 || range.end_minute > 1440 ||
            range.start_minute == range.end_minute) return false;
    }
    return true;
}

}  // namespace

Config::Config() : enabled(true), weekdays_mask(0x7Fu),
                   time_ranges(1, TimeRange(0, 1440)) {}

bool Parse(const std::string& text, Config* output, std::string* error) {
    if (!output) return Fail(error, 0, "output is null");
    if (text.size() > kMaximumConfigBytes)
        return Fail(error, 0, "configuration exceeds 16384 bytes");
    if (text.find('\0') != std::string::npos)
        return Fail(error, 0, "embedded NUL is not allowed");

    Config parsed;
    bool seen_enabled = false, seen_weekdays = false, seen_ranges = false;
    unsigned int line_number = 0;
    std::istringstream input(text);
    std::string line;
    while (std::getline(input, line)) {
        ++line_number;
        const std::string::size_type comment = line.find('#');
        if (comment != std::string::npos) line.resize(comment);
        line = Trim(line);
        if (line.empty()) continue;
        const std::string::size_type equal = line.find('=');
        if (equal == std::string::npos || line.find('=', equal + 1) != std::string::npos)
            return Fail(error, line_number, "expected one key=value assignment");
        const std::string key = Trim(line.substr(0, equal));
        const std::string value = Trim(line.substr(equal + 1));

        if (key == "enabled") {
            if (seen_enabled) return Fail(error, line_number, "duplicate enabled key");
            seen_enabled = true;
            if (value != "0" && value != "1")
                return Fail(error, line_number, "enabled must be 0 or 1");
            parsed.enabled = value == "1";
        } else if (key == "weekdays") {
            if (seen_weekdays) return Fail(error, line_number, "duplicate weekdays key");
            seen_weekdays = true;
            std::vector<std::string> days;
            if (!SplitList(value, &days) || days.size() > 7)
                return Fail(error, line_number, "weekdays must list unique values 1..7");
            parsed.weekdays_mask = 0;
            for (std::size_t i = 0; i < days.size(); ++i) {
                if (days[i].size() != 1 || days[i][0] < '1' || days[i][0] > '7')
                    return Fail(error, line_number, "weekday must be 1..7");
                const uint8_t bit = static_cast<uint8_t>(1u << (days[i][0] - '1'));
                if ((parsed.weekdays_mask & bit) != 0)
                    return Fail(error, line_number, "duplicate weekday");
                parsed.weekdays_mask = static_cast<uint8_t>(parsed.weekdays_mask | bit);
            }
        } else if (key == "time_ranges") {
            if (seen_ranges) return Fail(error, line_number, "duplicate time_ranges key");
            seen_ranges = true;
            std::vector<std::string> ranges;
            if (!SplitList(value, &ranges) || ranges.size() > kMaximumRanges)
                return Fail(error, line_number, "time_ranges requires 1..32 ranges");
            parsed.time_ranges.clear();
            for (std::size_t i = 0; i < ranges.size(); ++i) {
                const std::string::size_type dash = ranges[i].find('-');
                if (dash == std::string::npos || ranges[i].find('-', dash + 1) != std::string::npos)
                    return Fail(error, line_number, "range must be HH:MM-HH:MM");
                TimeRange range;
                if (!ClockMinute(Trim(ranges[i].substr(0, dash)), false, &range.start_minute) ||
                    !ClockMinute(Trim(ranges[i].substr(dash + 1)), true, &range.end_minute) ||
                    range.start_minute == range.end_minute)
                    return Fail(error, line_number, "invalid or zero-length time range");
                parsed.time_ranges.push_back(range);
            }
        } else {
            return Fail(error, line_number, "unknown key");
        }
    }
    if (!ValidConfig(parsed)) return Fail(error, 0, "invalid configuration");
    *output = parsed;
    if (error) error->clear();
    return true;
}

bool IsOpenAt(const Config& config, int weekday, int minute, int second) {
    if (weekday < 1 || weekday > 7 || minute < 0 || minute >= 1440 ||
        second < 0 || second >= 60 || !config.enabled || !ValidConfig(config)) {
        return false;
    }
    const unsigned int day = static_cast<unsigned int>(weekday - 1);
    const unsigned int previous_day = (day + 6u) % 7u;
    const bool today = (config.weekdays_mask & (1u << day)) != 0;
    const bool yesterday = (config.weekdays_mask & (1u << previous_day)) != 0;
    for (std::size_t i = 0; i < config.time_ranges.size(); ++i) {
        const TimeRange& range = config.time_ranges[i];
        if (range.end_minute > range.start_minute) {
            if (today && minute >= range.start_minute && minute < range.end_minute)
                return true;
        } else {
            if ((today && minute >= range.start_minute) ||
                (yesterday && minute < range.end_minute)) return true;
        }
    }
    return false;
}

bool SameConfig(const Config& left, const Config& right) {
    if (left.enabled != right.enabled || left.weekdays_mask != right.weekdays_mask ||
        left.time_ranges.size() != right.time_ranges.size()) return false;
    for (std::size_t i = 0; i < left.time_ranges.size(); ++i) {
        if (left.time_ranges[i].start_minute != right.time_ranges[i].start_minute ||
            left.time_ranges[i].end_minute != right.time_ranges[i].end_minute) return false;
    }
    return true;
}

}  // namespace raid_open_schedule
