#include "old_data/PVF/equipment/datamanager/broadcast_item_script_data.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

#include <algorithm>
#include <string>


typedef char stBroadCastItemScript_Size_Must_Be_0x24[
    (sizeof(stBroadCastItemScript) == 0x24) ? 1 : -1];

// IDA_EA: 0x8371694
// IDA_NAME: _ZN21stBroadCastItemScriptC2Ev
// DEMANGLED: stBroadCastItemScript::stBroadCastItemScript(void)
stBroadCastItemScript::stBroadCastItemScript()
    : common_items(), uncommon_items() {
    common_items.clear();
    uncommon_items.clear();
}

// IDA_EA: 0x837DE92
// IDA_NAME: _ZN21stBroadCastItemScriptD2Ev
// DEMANGLED: stBroadCastItemScript::~stBroadCastItemScript()
stBroadCastItemScript::~stBroadCastItemScript() {}

// IDA_EA: 0x8918CDC
// IDA_NAME: _ZNK21stBroadCastItemScript15checkCommonItemEi
// DEMANGLED: stBroadCastItemScript::checkCommonItem(int)const
int stBroadCastItemScript::checkCommonItem(int32_t item_id) const {
    return std::find(common_items.begin(), common_items.end(), item_id) !=
           common_items.end();
}

// IDA_EA: 0x8918D9C
// IDA_NAME: _ZNK21stBroadCastItemScript14isUnCommonItemEi
// DEMANGLED: stBroadCastItemScript::isUnCommonItem(int)const
int stBroadCastItemScript::isUnCommonItem(int32_t item_id) const {
    return uncommon_items.find(item_id) != uncommon_items.end();
}

// IDA_EA: 0x8918DFE
// IDA_NAME: _ZNK21stBroadCastItemScript23checkUnCommonNestedItemEii
// DEMANGLED: stBroadCastItemScript::checkUnCommonNestedItem(int,int)const
int stBroadCastItemScript::checkUnCommonNestedItem(
    int32_t item_id,
    int32_t nested_item_id) const {
    std::map<int, std::vector<int> >::const_iterator found =
        uncommon_items.find(item_id);
    if (found == uncommon_items.end()) {
        return 0;
    }
    const std::vector<int>& nested_items = found->second;
    return std::find(nested_items.begin(), nested_items.end(), nested_item_id) !=
           nested_items.end();
}

// IDA_EA: 0x8918F24
// IDA_NAME: _Z25ImportBroadCastItemScriptPKcR21stBroadCastItemScript
// DEMANGLED: ImportBroadCastItemScript(char const*,stBroadCastItemScript &)
int ImportBroadCastItemScript(const char* filename,
                              stBroadCastItemScript& script) {
    if (!filename || !loadRDARScriptFile("", filename)) {
        return 1;
    }

    std::vector<int> parsed_common_items;
    std::map<int, std::vector<int> > parsed_uncommon_items;
    bool saw_common_items = false;

    while (1) {
        const strict_rdar::Token section = strict_rdar::ReadToken();
        if (section.type == DNF_TOK_EOF) {
            break;
        }
        if (section.type != DNF_TOK_TYPE) {
            return 2;
        }

        if (section.text == "[common items]") {
            if (saw_common_items) {
                return 3;
            }
            saw_common_items = true;
            while (1) {
                const strict_rdar::Token token = strict_rdar::ReadToken();
                if (strict_rdar::IsInteger(token)) {
                    parsed_common_items.push_back(token.integer_value);
                    continue;
                }
                if (token.type != DNF_TOK_TYPE ||
                    token.text != "[/common items]") {
                    return 4;
                }
                break;
            }
        } else if (section.text == "[uncommon items]") {
            const strict_rdar::Token item = strict_rdar::ReadToken();
            if (!strict_rdar::IsInteger(item) ||
                parsed_uncommon_items.find(item.integer_value) !=
                    parsed_uncommon_items.end()) {
                return 5;
            }

            std::vector<int> nested_items;
            while (1) {
                const strict_rdar::Token token = strict_rdar::ReadToken();
                if (strict_rdar::IsInteger(token)) {
                    nested_items.push_back(token.integer_value);
                    continue;
                }
                if (token.type != DNF_TOK_TYPE ||
                    token.text != "[/uncommon items]") {
                    return 6;
                }
                break;
            }
            parsed_uncommon_items.insert(
                std::make_pair(item.integer_value, nested_items));
        } else {
            // Unknown DNF12 fields must be implemented before startup may
            // continue; silently stepping over their payload corrupts the
            // next top-level scan.
            return 7;
        }
    }

    if (!saw_common_items) {
        return 8;
    }

    script.common_items.swap(parsed_common_items);
    script.uncommon_items.swap(parsed_uncommon_items);
    return 0;
}
