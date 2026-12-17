#include "old_data/PVF/event/in_game_event_info_import.h"

#include "old_game/activity/schedule/event_value_types.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"

#include <string>

// IDA_EA: 0x897EB59
// IDA_NAME: _Z25importInGameEventInfoListP19InGameEventInfoListPKc
// DEMANGLED: importInGameEventInfoList(InGameEventInfoList *,char const*)
int importInGameEventInfoList(InGameEventInfoList* info_list,
                              const char* filename) {
    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    std::string tag;
    InGameEventInfo event_info;
    while (ScanType(tag, true) == 1) {
        if (tag == "[/event_list]") {
            return 1;
        }
        if (tag == "[idx]") {
            int value = 0;
            ScanInt(&value);
            event_info.first_dword = static_cast<uint32_t>(value);
            ScanStr(&event_info.event_name);
        } else if (tag == "[record type]") {
            int value = 0;
            ScanInt(&value);
            event_info.second_dword = static_cast<uint32_t>(value);
        } else if (tag == "[start]") {
            int value = 0;
            ScanInt(&value);
            event_info.third_dword = static_cast<uint32_t>(value);
        } else if (tag == "[end]") {
            int value = 0;
            ScanInt(&value);
            event_info.fourth_dword = static_cast<uint32_t>(value);
        } else if (tag == "[state]") {
            int value = 0;
            ScanInt(&value);
            event_info.fifth_dword = static_cast<uint32_t>(value);
        } else if (tag == "[/event]") {
            info_list->insertEventInfo(
                static_cast<int>(event_info.second_dword), event_info);
        }
    }

    return 0;
}
