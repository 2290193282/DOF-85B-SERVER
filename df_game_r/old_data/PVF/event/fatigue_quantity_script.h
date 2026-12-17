#ifndef OLDSRV_OLD_DATA_PVF_EVENT_FATIGUE_QUANTITY_SCRIPT_H_
#define OLDSRV_OLD_DATA_PVF_EVENT_FATIGUE_QUANTITY_SCRIPT_H_

#include <stdint.h>

#include <string>

#include "old_game/activity/schedule/in_game_event_script.h"

// Script model for Event/FatigueQuantity.evt.  The three fields after
// user_type are present in the DNF12 target importer and must not be silently
// discarded when active event 408 is initialized.
struct FatigueQuantityScript : public InGameEventScript {
    FatigueQuantityScript();

    void reset();
    bool validate() const;
    void swap(FatigueQuantityScript& other);

    std::string db_table_name;
    uint8_t user_type;
    uint8_t fatigue_accelerate_use;
    uint8_t pc_room_no_record;
    std::string pc_room_no_record_table;
};

int importFatigueQuantityEventScript(FatigueQuantityScript* script,
                                     const char* filename);

#endif  // OLDSRV_OLD_DATA_PVF_EVENT_FATIGUE_QUANTITY_SCRIPT_H_
