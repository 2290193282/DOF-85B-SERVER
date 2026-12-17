#include "old_data/PVF/data/datamanager/db_log_item.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string.h>
#include <limits.h>

#include <string>

namespace {

struct DBLogScriptToken {
    DBLogScriptToken() : type(DNF_TOK_ERROR), int_value(0), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    std::string text;
};

DBLogScriptToken ReadDBLogToken() {
    DBLogScriptToken token;
    float float_value = 0.0f;
    token.type = ScanAll(&token.int_value, &float_value, &token.text);
    return token;
}

bool IsDBLogInteger(const DBLogScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsDBLogTag(const DBLogScriptToken& token, const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadDBLogSection(const char* close_tag,
                      int log_type,
                      std::vector<stDBLogItem>* items) {
    int row_count = 0;
    while (1) {
        const DBLogScriptToken first = ReadDBLogToken();
        if (IsDBLogTag(first, close_tag)) {
            return row_count > 0;
        }
        if (!IsDBLogInteger(first) || first.int_value <= 0) {
            return false;
        }

        const DBLogScriptToken timestamp = ReadDBLogToken();
        long expire_time = 0;
        if (timestamp.type != DNF_TOK_STRING ||
            !ConvertStringToTime(timestamp.text, expire_time) ||
            expire_time < INT_MIN || expire_time > INT_MAX) {
            return false;
        }

        stDBLogItem item;
        memset(&item, 0, sizeof(item));
        item.item_id = first.int_value;
        item.expire_time = static_cast<int32_t>(expire_time);
        item.log_type = log_type;
        items->push_back(item);
        ++row_count;
    }
}

}  // namespace


typedef char stDBLogItem_Size_Must_Be_0x0c[
    (sizeof(stDBLogItem) == 0x0c) ? 1 : -1];

// IDA_EA: 0x893EEA0
// IDA_NAME: _ZN11stDBLogItemD2Ev
// DEMANGLED: stDBLogItem::~stDBLogItem()
stDBLogItem::~stDBLogItem() {}

// IDA_EA: 0x890DBBA
// IDA_NAME: _Z15importDBLogItemPcPSt6vectorI11stDBLogItemSaIS1_EE
// DEMANGLED: importDBLogItem(char *,std::vector<stDBLogItem,std::allocator<stDBLogItem>> *)
int importDBLogItem(char* filename, std::vector<stDBLogItem>* items) {
    if (filename == 0 || items == 0 ||
        !loadRDARScriptFile("", filename)) {
        return 0;
    }

    items->clear();
    bool saw_section = false;
    while (1) {
        const DBLogScriptToken tag = ReadDBLogToken();
        if (tag.type == DNF_TOK_EOF) {
            return saw_section && !items->empty() ? 1 : 0;
        }
        if (IsDBLogTag(tag, "[dblog item]")) {
            if (!ReadDBLogSection("[/dblog item]",
                                  DB_LOG_ITEM_UNIFIED,
                                  items)) {
                return 0;
            }
        } else if (IsDBLogTag(tag, "[dblog buyitem]")) {
            if (!ReadDBLogSection("[/dblog buyitem]",
                                  DB_LOG_ITEM_ON_BUY,
                                  items)) {
                return 0;
            }
        } else if (IsDBLogTag(tag, "[dblog getitem]")) {
            if (!ReadDBLogSection("[/dblog getitem]",
                                  DB_LOG_ITEM_ON_GET,
                                  items)) {
                return 0;
            }
        } else {
            return 0;
        }
        saw_section = true;
    }
}
