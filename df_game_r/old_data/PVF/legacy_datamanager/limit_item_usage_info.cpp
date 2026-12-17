#include "old_data/PVF/equipment/datamanager/limit_item_usage_info.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <limits.h>
#include <string>


namespace {

struct LimitItemScriptToken {
    LimitItemScriptToken() : type(DNF_TOK_ERROR), int_value(0), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    std::string text;
};

LimitItemScriptToken ReadToken() {
    LimitItemScriptToken token;
    float float_value = 0.0f;
    token.type = ScanAll(&token.int_value, &float_value, &token.text);
    return token;
}

bool IsInteger(const LimitItemScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsTag(const LimitItemScriptToken& token, const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadInteger(int* output) {
    const LimitItemScriptToken token = ReadToken();
    if (output == 0 || !IsInteger(token)) {
        return false;
    }
    *output = token.int_value;
    return true;
}

bool ReadString(std::string* output) {
    const LimitItemScriptToken token = ReadToken();
    if (output == 0 || token.type != DNF_TOK_STRING) {
        return false;
    }
    *output = token.text;
    return true;
}

bool ReadTimestamp(int* output) {
    std::string text;
    long value = 0;
    if (!ReadString(&text) || !ConvertStringToTime(text, value) ||
        value < INT_MIN || value > INT_MAX || output == 0) {
        return false;
    }
    *output = static_cast<int>(value);
    return true;
}

bool ReadResetItems(stLimitItemUsageInfoEx* info) {
    while (1) {
        const LimitItemScriptToken first = ReadToken();
        if (IsTag(first, "[/reset item]")) {
            return true;
        }
        if (!IsInteger(first) || first.int_value <= 0) {
            return false;
        }

        int reset_time = 0;
        if (!ReadTimestamp(&reset_time)) {
            return false;
        }
        info->reset_item_info.Add(first.int_value, reset_time);
    }
}

bool ReadRefillItems(stLimitItemUsageInfoEx* info) {
    while (1) {
        const LimitItemScriptToken first = ReadToken();
        if (IsTag(first, "[/refill item]")) {
            return true;
        }
        if (!IsInteger(first) || first.int_value <= 0) {
            return false;
        }

        int refill_count = 0;
        int refill_time = 0;
        int refill_mode = 0;
        if (!ReadInteger(&refill_count) || refill_count < 0 ||
            !ReadTimestamp(&refill_time) ||
            !ReadInteger(&refill_mode) || refill_mode < 0 ||
            refill_mode > 1) {
            return false;
        }
        info->refill_item_info.Add(first.int_value,
                                   refill_count,
                                   refill_time,
                                   refill_mode);
    }
}

bool ReadEmptyCharacDailyItemMail(stLimitItemUsageInfoEx* info) {
    const LimitItemScriptToken close = ReadToken();
    if (!IsTag(close, "[/charac daily item mail]")) {
        return false;
    }
    info->charac_daily_item_mail_info.rows.clear();
    return true;
}

bool ReadAccountRefillItems(stLimitItemUsageInfoEx* info) {
    while (1) {
        const LimitItemScriptToken first = ReadToken();
        if (IsTag(first, "[/account refill item]")) {
            return true;
        }
        if (!IsInteger(first) || first.int_value <= 0) {
            return false;
        }

        int refill_count = 0;
        int start_time = 0;
        int end_time = 0;
        int refill_mode = 0;
        std::string weekday_text;
        unsigned int weekday = 0;
        if (!ReadInteger(&refill_count) || refill_count < 0 ||
            !ReadTimestamp(&start_time) ||
            !ReadTimestamp(&end_time) || start_time > end_time ||
            !ReadInteger(&refill_mode) || refill_mode < 0 ||
            refill_mode > 1 ||
            !ReadString(&weekday_text) ||
            !ConvertWeekdayStringToInt(weekday_text, weekday)) {
            return false;
        }

        info->account_refill_item_info.Add(first.int_value,
                                           refill_count,
                                           start_time,
                                           end_time,
                                           refill_mode,
                                           weekday);
    }
}

bool ReadLimitUsageItems(stLimitItemUsageInfoEx* info) {
    while (1) {
        const LimitItemScriptToken first = ReadToken();
        if (first.type == DNF_TOK_EOF) {
            return true;
        }
        if (!IsInteger(first) || first.int_value < 0 ||
            first.int_value > 255) {
            return false;
        }

        int item_id = 0;
        int usage_count = 0;
        if (!ReadInteger(&item_id) || item_id < 0 ||
            !ReadInteger(&usage_count) || usage_count < 0) {
            return false;
        }
        info->limit_item_usage_info.Add(
            static_cast<char>(first.int_value), item_id, usage_count);
    }
}

}  // namespace


// IDA_EA: 0x890D871
// IDA_NAME: _Z24importLimitItemUsageInfoPcP22stLimitItemUsageInfoEx
// DEMANGLED: importLimitItemUsageInfo(char *,stLimitItemUsageInfoEx *)
int importLimitItemUsageInfo(char* filename,
                             stLimitItemUsageInfoEx* info) {
    if (filename == 0 || info == 0 ||
        !loadRDARScriptFile("", filename)) {
        return 0;
    }

    info->limit_item_usage_info.values.clear();
    info->reset_item_info.values.clear();
    info->refill_item_info.values.clear();
    info->charac_daily_item_mail_info.rows.clear();
    info->account_refill_item_info.values.clear();

    if (!IsTag(ReadToken(), "[reset item]") ||
        !ReadResetItems(info) ||
        !IsTag(ReadToken(), "[refill item]") ||
        !ReadRefillItems(info) ||
        !IsTag(ReadToken(), "[charac daily item mail]") ||
        !ReadEmptyCharacDailyItemMail(info) ||
        !IsTag(ReadToken(), "[account refill item]") ||
        !ReadAccountRefillItems(info) ||
        !IsTag(ReadToken(), "[Limit Item Usage Info]") ||
        !ReadLimitUsageItems(info)) {
        return 0;
    }

    return 1;
}
