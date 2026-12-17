#include "old_data/PVF/event/fatigue_quantity_script.h"

#include <utility>

#include "old_data/PVF/common/datamanager/rdar_script.h"

namespace {
#if !defined(_MSC_VER)
// The production x86 GNU ABI uses four-byte COW strings.  The DNF12 target
// adds two flags and the PC-room exclusion table after the old 0x10 layout.
typedef char FatigueQuantityScript_Size_Must_Be_0x14[
    (sizeof(FatigueQuantityScript) == 0x14) ? 1 : -1];
#endif
}  // namespace

// CLIENT_IDA_EVIDENCE: FatigueQuantityScript_Construct@0x02267510.
FatigueQuantityScript::FatigueQuantityScript()
    : InGameEventScript(),
      db_table_name(),
      user_type(0),
      fatigue_accelerate_use(0),
      pc_room_no_record(0),
      pc_room_no_record_table() {
    reset();
}

void FatigueQuantityScript::reset() {
    event_name.clear();
    script_file.clear();
    db_table_name.clear();
    user_type = 0;
    fatigue_accelerate_use = 0;
    pc_room_no_record = 0;
    pc_room_no_record_table.clear();
}

bool FatigueQuantityScript::validate() const {
    return !event_name.empty() && !script_file.empty() &&
           !db_table_name.empty() && fatigue_accelerate_use <= 1u &&
           pc_room_no_record <= 1u &&
           (!pc_room_no_record || !pc_room_no_record_table.empty());
}

void FatigueQuantityScript::swap(FatigueQuantityScript& other) {
    event_name.swap(other.event_name);
    script_file.swap(other.script_file);
    db_table_name.swap(other.db_table_name);
    std::swap(user_type, other.user_type);
    std::swap(fatigue_accelerate_use, other.fatigue_accelerate_use);
    std::swap(pc_room_no_record, other.pc_room_no_record);
    pc_room_no_record_table.swap(other.pc_room_no_record_table);
}

// CLIENT_IDA_EVIDENCE: ImportFatigueQuantityEventScript@0x022697E0 stores
// db/user at +0x40/+0x60 and the target-only flags/table at +0x61/+0x62/+0x64.
int importFatigueQuantityEventScript(FatigueQuantityScript* script,
                                     const char* filename) {
    if (!script || !filename || !loadRDARScriptFile("Event/", filename)) {
        return 0;
    }

    FatigueQuantityScript candidate;
    std::string tag;
    bool event_open = false;
    bool title_seen = false;
    bool explain_seen = false;
    bool db_table_seen = false;
    bool user_type_seen = false;
    bool fatigue_accelerate_seen = false;
    bool pc_room_no_record_seen = false;
    bool pc_room_no_record_table_seen = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[event]") {
            if (event_open) {
                return 0;
            }
            event_open = true;
            continue;
        }
        if (tag == "[/event]") {
            if (!event_open || !title_seen || !explain_seen ||
                !db_table_seen || !user_type_seen ||
                !fatigue_accelerate_seen || !pc_room_no_record_seen ||
                !pc_room_no_record_table_seen || !candidate.validate() ||
                g_dnfLex.getToken() != DNF_TOK_EOF) {
                return 0;
            }
            script->swap(candidate);
            return 1;
        }
        if (!event_open) {
            return 0;
        }

        bool success = true;
        if (tag == "[title]") {
            if (title_seen || ScanStr(&candidate.event_name) != 1) {
                return 0;
            }
            title_seen = true;
        } else if (tag == "[explain]") {
            if (explain_seen || ScanStr(&candidate.script_file) != 1) {
                return 0;
            }
            explain_seen = true;
        } else if (tag == "[db table]") {
            if (db_table_seen || ScanStr(&candidate.db_table_name) != 1) {
                return 0;
            }
            db_table_seen = true;
        } else if (tag == "[user type]") {
            if (user_type_seen) {
                return 0;
            }
            const int value = ScanInt(&success);
            if (!success || value < 0 || value > 255) {
                return 0;
            }
            candidate.user_type = static_cast<uint8_t>(value);
            user_type_seen = true;
        } else if (tag == "[fatigue accelerate use]") {
            if (fatigue_accelerate_seen) {
                return 0;
            }
            const int value = ScanInt(&success);
            if (!success) {
                return 0;
            }
            candidate.fatigue_accelerate_use = value ? 1u : 0u;
            fatigue_accelerate_seen = true;
        } else if (tag == "[pcroom no record]") {
            if (pc_room_no_record_seen) {
                return 0;
            }
            const int value = ScanInt(&success);
            if (!success) {
                return 0;
            }
            candidate.pc_room_no_record = value ? 1u : 0u;
            pc_room_no_record_seen = true;
        } else if (tag == "[pcroom no record table]") {
            if (pc_room_no_record_table_seen ||
                ScanStr(&candidate.pc_room_no_record_table) != 1) {
                return 0;
            }
            pc_room_no_record_table_seen = true;
        } else {
            return 0;
        }
    }

    return 0;
}
