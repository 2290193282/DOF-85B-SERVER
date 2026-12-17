#include "old_data/PVF/data/datamanager/daily_schedule_script.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

#include <string>
#include <string.h>


// IDA_EA: 0x891826C
// IDA_NAME: _Z28importDailyScheduleEtcScriptPKcRSt6vectorI14_DailyScheduleSaIS2_EE
// DEMANGLED: importDailyScheduleEtcScript(char const*,std::vector<_DailySchedule,std::allocator<_DailySchedule>> &)
int importDailyScheduleEtcScript(const char* filename,
                                 std::vector<_DailySchedule>& schedules) {
    if (!filename || loadRDARScriptFile("", filename) != 1) {
        return 14071;
    }

    if (!strict_rdar::ReadType("[schedule]")) {
        return 14072;
    }

    std::vector<_DailySchedule> parsed;
    while (1) {
        const strict_rdar::Token first = strict_rdar::ReadToken();
        if (first.type == DNF_TOK_TYPE) {
            if (first.text != "[/schedule]") {
                return 14073;
            }
            break;
        }
        if (!strict_rdar::IsInteger(first)) {
            return 14074;
        }

        _DailySchedule schedule;
        ::memset(&schedule, 0, sizeof(schedule));
        schedule.dword_00 = first.integer_value;
        int schedule_type = 0;
        int schedule_id = 0;
        if (!strict_rdar::ReadInteger(&schedule_type) ||
            !strict_rdar::ReadInteger(&schedule_id)) {
            return 14075;
        }
        schedule.schedule_type = schedule_type;
        schedule.schedule_id = static_cast<unsigned int>(schedule_id);

        std::string start_date;
        std::string end_date;
        std::string weekday_text;
        std::string start_time_text;
        std::string end_time_text;
        if (!strict_rdar::ReadString(&start_date)) {
            return 14111;
        }
        if (!strict_rdar::ReadString(&end_date)) {
            return 14113;
        }
        if (!strict_rdar::ReadString(&weekday_text)) {
            return 14115;
        }
        if (!strict_rdar::ReadString(&start_time_text)) {
            return 14117;
        }
        if (!strict_rdar::ReadString(&end_time_text)) {
            return 14119;
        }

        long start_date_value = 0;
        if (ConvertStringToTime(start_date, start_date_value) != 1) {
            return 14122;
        }
        schedule.timing.start_date_sec =
            static_cast<int32_t>(start_date_value);

        long end_date_value = 0;
        if (ConvertStringToTime(end_date, end_date_value) != 1) {
            return 14124;
        }
        schedule.timing.end_date_sec =
            static_cast<int32_t>(end_date_value);

        unsigned int weekday = 0;
        if (ConvertWeekdayStringToInt(weekday_text, weekday) != 1) {
            return 14128;
        }
        schedule.timing.weekday = weekday;

        if (ConvertHHMMSSStringToInt(start_time_text,
                                     schedule.timing.start_hour,
                                     schedule.timing.start_minute,
                                     schedule.timing.start_second) != 1) {
            return 14133;
        }
        if (ConvertHHMMSSStringToInt(end_time_text,
                                     schedule.timing.end_hour,
                                     schedule.timing.end_minute,
                                     schedule.timing.end_second) != 1) {
            return 14135;
        }
        parsed.push_back(schedule);
    }

    if (!strict_rdar::ReadEndOfFile()) {
        return 14136;
    }

    schedules.swap(parsed);
    return 0;
}
