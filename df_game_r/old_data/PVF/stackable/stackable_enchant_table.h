#ifndef OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_ENCHANT_TABLE_H_
#define OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_ENCHANT_TABLE_H_

#include <stddef.h>

#include <map>
#include <vector>

#include "old_data/PVF/equipment/datamanager/equipment_script.h"

// One DNF12 stackable enchant row keeps the official server parameter prefix
// and the target-client condition/action bytecode as a typed sidecar.  This
// avoids changing the 0x480 EquipmentParameterInfo ABI embedded throughout
// the official 0828 equipment framework.
struct StackableEnchantParameterInfo {
    StackableEnchantParameterInfo() : parameter(), scripts() {}

    StackableEnchantParameterInfo* clear() {
        parameter.clear();
        scripts.clear();
        return this;
    }

    EquipmentParameterInfo parameter;
    EquipmentParameterScriptData scripts;
};

typedef std::map<int, std::vector<StackableEnchantParameterInfo> >
    StackableEnchantTable;

static_assert(offsetof(StackableEnchantParameterInfo, scripts) == 0x480u &&
                  sizeof(StackableEnchantParameterInfo) == 0x498u,
              "stackable enchant parameter projection layout drifted");
static_assert(sizeof(StackableEnchantTable) == 0x18u,
              "stackable enchant table must retain the i386 map ABI");

#endif  // OLDSRV_OLD_DATA_PVF_STACKABLE_STACKABLE_ENCHANT_TABLE_H_
